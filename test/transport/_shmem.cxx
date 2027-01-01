/********************************************************************************
 *    Copyright (C) 2021 GSI Helmholtzzentrum fuer Schwerionenforschung GmbH    *
 *                                                                              *
 *              This software is distributed under the terms of the             *
 *              GNU Lesser General Public Licence (LGPL) version 3,             *
 *                  copied verbatim in the file "LICENSE"                       *
 ********************************************************************************/

#include <fairlogger/Logger.h>
#include <fairmq/ProgOptions.h>
#include <fairmq/shmem/Common.h>
#include <fairmq/shmem/Monitor.h>
#include <fairmq/shmem/UnmanagedRegion.h>
#include <fairmq/tools/Unique.h>
#include <fairmq/TransportFactory.h>

#include <boost/interprocess/managed_shared_memory.hpp>
#include <boost/interprocess/sync/interprocess_mutex.hpp>
#include <boost/interprocess/sync/scoped_lock.hpp>

#include <helper/Sync.h>
#include <helper/Transport.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <unistd.h> // getpid

namespace
{

using namespace std;
using namespace fair::mq;

void GetFreeMemory()
{
    ProgOptions config;
    string const sessionId(test::Configure(config));

    ASSERT_THROW(shmem::Monitor::GetFreeMemory(shmem::SessionId{sessionId}, 0), shmem::Monitor::MonitorError);

    auto factory = TransportFactory::CreateTransportFactory("shmem", tools::Uuid(), &config);

    ASSERT_NO_THROW(shmem::Monitor::GetFreeMemory(shmem::SessionId{sessionId}, 0));
    ASSERT_THROW(shmem::Monitor::GetFreeMemory(shmem::SessionId{sessionId}, 1), shmem::Monitor::MonitorError);
}

TEST(Monitor, GetFreeMemory)
{
    GetFreeMemory();
}

auto ShmConfig(ProgOptions& config, bool noCleanup) -> shmem::SessionId
{
    shmem::SessionId const session{test::Configure(config)};
    // Without the monitor: it would clean up the segment of a closed factory.
    config.SetProperty<bool>("shm-monitor", false);
    config.SetProperty<bool>("shm-no-cleanup", noCleanup);
    return session;
}

TEST(Monitor, SegmentIsPresent)
{
    ProgOptions config;
    auto const session = ShmConfig(config, false);

    EXPECT_FALSE(shmem::Monitor::SegmentIsPresent(session, 0));
    {
        auto factory = TransportFactory::CreateTransportFactory("shmem", tools::Uuid(), &config);
        EXPECT_TRUE(shmem::Monitor::SegmentIsPresent(session, 0));
        EXPECT_FALSE(shmem::Monitor::SegmentIsPresent(session, 1));
    }
    EXPECT_FALSE(shmem::Monitor::SegmentIsPresent(session, 0));
}

TEST(Monitor, RegionIsPresent)
{
    ProgOptions config;
    auto const session = ShmConfig(config, false);
    auto factory = TransportFactory::CreateTransportFactory("shmem", tools::Uuid(), &config);

    uint16_t id = 0;
    {
        auto region = factory->CreateUnmanagedRegion(10000, [](void*, size_t, void*) {});
        id = region->GetId();
        EXPECT_TRUE(shmem::Monitor::RegionIsPresent(session, id));
    }
    EXPECT_FALSE(shmem::Monitor::RegionIsPresent(session, id));
}

TEST(Monitor, CleanupAfterNoCleanup)
{
    ProgOptions config;
    auto const session = ShmConfig(config, true);
    {
        auto factory = TransportFactory::CreateTransportFactory("shmem", tools::Uuid(), &config);
        auto msg = factory->CreateMessage(1000);
    }
    // shm-no-cleanup: the segment stays after the factory is gone.
    ASSERT_TRUE(shmem::Monitor::SegmentIsPresent(session, 0));

    auto const removed = shmem::Monitor::Cleanup(session, false);
    EXPECT_FALSE(removed.empty());
    EXPECT_FALSE(shmem::Monitor::SegmentIsPresent(session, 0));
}

#ifdef FAIRMQ_DEBUG_MODE
TEST(Monitor, GetDebugInfo)
{
    ProgOptions config;
    auto const session = ShmConfig(config, false);
    auto factory = TransportFactory::CreateTransportFactory("shmem", tools::Uuid(), &config);
    auto msg1 = factory->CreateMessage(100);
    auto msg2 = factory->CreateMessage(200);

    auto const info = shmem::Monitor::GetDebugInfo(session);
    ASSERT_EQ(info.count(0), 1U);
    vector<size_t> sizes;
    for (auto const& buffer : info.at(0)) {
        EXPECT_EQ(buffer.fPid, getpid());
        sizes.push_back(buffer.fSize);
    }
    sort(sizes.begin(), sizes.end());
    EXPECT_EQ(sizes, (vector<size_t>{100, 200}));
}
#endif

TEST(ShmemMutex, TeardownTimesOutWhenMutexLocked)
{
    using namespace boost::interprocess;

    ProgOptions config;
    auto const session = ShmConfig(config, false);
    config.SetProperty<unsigned int>("shm-mutex-timeout", 150);
    auto const shmId = shmem::makeShmIdStr(session.sessionId);

    auto factory = TransportFactory::CreateTransportFactory("shmem", tools::Uuid(), &config);
    auto region = factory->CreateUnmanagedRegion(4096, [](void*, size_t, void*) {});

    test::Semaphore initialEvent;
    bool observedInitial = false;
    factory->SubscribeToRegionEvents([&](RegionInfo) {
        if (!observedInitial) {
            observedInitial = true;
            initialEvent.Signal();
        }
    });
    ASSERT_TRUE(initialEvent.Wait());

    std::mutex logMtx;
    std::vector<std::string> errorLogs;
    std::string const sinkKey = "shm_mutex_timeout_" + shmId;
    fair::Logger::AddCustomSink(
        sinkKey,
        fair::Severity::error,
        [&](const std::string& content, const fair::LogMetaData&) {
            std::lock_guard<std::mutex> lock(logMtx);
            errorLogs.push_back(content);
        });
    struct SinkGuard {
        std::string key;
        ~SinkGuard() { fair::Logger::RemoveCustomSink(key); }
    } sinkGuard{sinkKey};

    managed_shared_memory mngSegment(open_only, shmem::MakeShmName(shmId, "mng").c_str());
    auto* shmMtx = mngSegment.find<interprocess_mutex>(unique_instance).first;
    auto* eventCounter = mngSegment.find<shmem::EventCounter>(unique_instance).first;
    ASSERT_NE(shmMtx, nullptr);
    ASSERT_NE(eventCounter, nullptr);

    bool getRegionInfoEmpty = false;
    {
        boost::interprocess::scoped_lock<interprocess_mutex> held(*shmMtx);
        // Trigger RegionEventsSubscription() to enter GetRegionInfo() while the mutex is held.
        (eventCounter->fCount)++;
        std::this_thread::sleep_for(std::chrono::milliseconds(80));

        std::promise<void> donePromise;
        auto doneFuture = donePromise.get_future();
        std::thread teardownThread([&]() {
            region.reset();
            getRegionInfoEmpty = factory->GetRegionInfo().empty();
            factory.reset();
            donePromise.set_value();
        });

        auto const status = doneFuture.wait_for(std::chrono::seconds(10));
        if (status == std::future_status::ready) {
            teardownThread.join();
        } else {
            held.unlock();
            teardownThread.join();
            FAIL() << "Teardown blocked while session mutex was held";
        }
    }

    shmem::Monitor::Cleanup(shmem::ShmId{shmId});

    EXPECT_TRUE(getRegionInfoEmpty);

    std::string const expectedMsg =
        "The session memory is locked by a stopped process. Run `fairmq-shmmonitor --cleanup`.";
    int timeoutLogCount = 0;
    {
        std::lock_guard<std::mutex> lock(logMtx);
        for (const auto& msg : errorLogs) {
            if (msg.find(expectedMsg) != std::string::npos) {
                ++timeoutLogCount;
            }
        }
    }
    EXPECT_GE(timeoutLogCount, 3);
}

TEST(ShmemMutex, ManagedAndUnmanagedZeroAndMlock)
{
    ProgOptions config;
    auto const session = ShmConfig(config, false);
    config.SetProperty<size_t>("shm-segment-size", 16384);
    config.SetProperty<bool>("shm-mlock-segment-on-creation", true);
    config.SetProperty<bool>("shm-zero-segment-on-creation", true);

    auto factory = TransportFactory::CreateTransportFactory("shmem", tools::Uuid(), &config);

    RegionConfig rCfg;
    rCfg.lock = true;
    rCfg.zero = true;
    constexpr size_t regionSize = 4096;
    auto region = factory->CreateUnmanagedRegion(regionSize, [](void*, size_t, void*) {}, rCfg);
    ASSERT_NE(region, nullptr);
    ASSERT_EQ(region->GetSize(), regionSize);

    array<char, regionSize> expectedZeros{};
    EXPECT_EQ(std::memcmp(expectedZeros.data(), region->GetData(), regionSize), 0);
    EXPECT_TRUE(shmem::Monitor::RegionIsPresent(session, region->GetId()));

    auto const infos = factory->GetRegionInfo();
    auto const foundRegion = std::any_of(infos.begin(), infos.end(), [&](const RegionInfo& info) {
        return !info.managed && info.id == region->GetId() && info.event == RegionEvent::created;
    });
    EXPECT_TRUE(foundRegion);

    region.reset();
    factory.reset();
    EXPECT_FALSE(shmem::Monitor::SegmentIsPresent(session, 0));
}

TEST(ShmemMutex, ConcurrentStartMonitor)
{
    ProgOptions config;
    test::Configure(config);
    config.SetProperty<size_t>("shm-segment-size", 16384);
    config.SetProperty<bool>("shm-monitor", true);

    auto factory1 = TransportFactory::CreateTransportFactory("shmem", tools::Uuid(), &config);
    auto factory2 = TransportFactory::CreateTransportFactory("shmem", tools::Uuid(), &config);
    ASSERT_NE(factory1, nullptr);
    ASSERT_NE(factory2, nullptr);
}

TEST(ShmemMutex, StandaloneUnmanagedRegionLocksSessionMutex)
{
    using namespace boost::interprocess;

    ProgOptions config;
    auto const session = ShmConfig(config, false);
    auto const shmId = shmem::makeShmIdStr(session.sessionId);

    auto factory = TransportFactory::CreateTransportFactory("shmem", tools::Uuid(), &config);

    managed_shared_memory mngSegment(open_only, shmem::MakeShmName(shmId, "mng").c_str());
    auto* shmMtx = mngSegment.find<interprocess_mutex>(unique_instance).first;
    ASSERT_NE(shmMtx, nullptr);

    constexpr uint16_t regionId = 200;
    std::promise<void> donePromise;
    auto doneFuture = donePromise.get_future();
    std::unique_ptr<shmem::UnmanagedRegion> region;

    std::future_status waitAfterUnlockStatus = std::future_status::timeout;
    {
        boost::interprocess::scoped_lock<interprocess_mutex> held(*shmMtx);
        std::thread creator([&]() {
            region = std::make_unique<shmem::UnmanagedRegion>(shmId, regionId, 4096);
            donePromise.set_value();
        });

        EXPECT_EQ(doneFuture.wait_for(std::chrono::milliseconds(50)), std::future_status::timeout);
        held.unlock();

        waitAfterUnlockStatus = doneFuture.wait_for(std::chrono::seconds(10));
        creator.join();
    }

    ASSERT_EQ(waitAfterUnlockStatus, std::future_status::ready);
    ASSERT_NE(region, nullptr);
    EXPECT_TRUE(shmem::Monitor::RegionIsPresent(session, regionId));
}

} // namespace
