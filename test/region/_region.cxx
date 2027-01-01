/********************************************************************************
 *    Copyright (C) 2017 GSI Helmholtzzentrum fuer Schwerionenforschung GmbH    *
 *                                                                              *
 *              This software is distributed under the terms of the             *
 *              GNU Lesser General Public Licence (LGPL) version 3,             *
 *                  copied verbatim in the file "LICENSE"                       *
 ********************************************************************************/

#include <fairmq/shmem/Common.h>
#include <fairmq/shmem/Monitor.h>
#include <fairmq/shmem/Segment.h>
#include <fairmq/shmem/UnmanagedRegion.h>

#include <fairmq/TransportFactory.h>
#include <fairmq/ProgOptions.h>
#include <fairmq/tools/Unique.h>
#include <fairmq/tools/Strings.h>

#include <fairlogger/Logger.h>

#include <boost/interprocess/shared_memory_object.hpp>

#include <helper/Sync.h>

#include <helper/Transport.h>
#include <helper/TransportParam.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <map>
#include <memory> // make_unique
#include <string>
#include <thread>
#include <utility> // pair
#include <vector> // pair

namespace
{

using namespace std;
using namespace fair::mq;

struct ShmOwner
{
    ShmOwner(const string& sessionId,
             const vector<pair<uint16_t, size_t>>& segments,
             const vector<pair<uint16_t, size_t>>& regions)
        : fShmId(fair::mq::shmem::makeShmIdStr(sessionId))
    {
        LOG(info) << "ShmOwner: creating segments";
        for (auto [id, size] : segments) {
            fSegments.emplace(id, fair::mq::shmem::Segment(fShmId, id, size, fair::mq::shmem::rbTreeBestFit));
        }
        LOG(info) << "ShmOwner: creating regions";
        for (auto [id, size] : regions) {
            fRegions.emplace(id, make_unique<fair::mq::shmem::UnmanagedRegion>(fShmId, id, size));
        }
    }

    ~ShmOwner()
    {
        LOG(info) << "ShmOwner: cleaning up";
        fair::mq::shmem::Monitor::Cleanup(fair::mq::shmem::ShmId{fShmId});
    }

    string fShmId;
    map<uint16_t, fair::mq::shmem::Segment> fSegments;
    map<uint16_t, unique_ptr<fair::mq::shmem::UnmanagedRegion>> fRegions;
};

void RegionsSizeMismatch()
{
    size_t session = tools::UuidHash();

    ProgOptions config;
    test::Configure(config, to_string(session));

    auto factory = TransportFactory::CreateTransportFactory("shmem", tools::Uuid(), &config);

    fair::mq::RegionConfig rCfg;
    rCfg.id = 10;
    UnmanagedRegionPtr region1 = nullptr;
    ASSERT_NO_THROW(region1 = factory->CreateUnmanagedRegion(10000, [](void*, size_t, void*) {}, rCfg));
    ASSERT_NE(region1, nullptr);
    UnmanagedRegionPtr region2 = nullptr;
    ASSERT_THROW(region2 = factory->CreateUnmanagedRegion(16000, [](void*, size_t, void*) {}, rCfg), fair::mq::TransportError);
    ASSERT_EQ(region2, nullptr);
}

void RegionsCache(const string& transport, const string& name)
{
    test::IpcAddress const address1(tools::ToString(name, "_", transport, "_1"));
    test::IpcAddress const address2(tools::ToString(name, "_", transport, "_2"));
    size_t session1 = tools::UuidHash();
    size_t session2 = tools::UuidHash();

    ProgOptions config1;
    ProgOptions config2;
    test::Configure(config1, to_string(session1));
    test::Configure(config2, to_string(session2));

    auto factory1 = TransportFactory::CreateTransportFactory(transport, tools::Uuid(), &config1);
    auto factory2 = TransportFactory::CreateTransportFactory(transport, tools::Uuid(), &config2);

    auto region1 = factory1->CreateUnmanagedRegion(1000000, [](void*, size_t, void*) {});
    auto region2 = factory2->CreateUnmanagedRegion(1000000, [](void*, size_t, void*) {});
    void* r1ptr = region1->GetData();
    void* r2ptr = region2->GetData();

    Channel push1("Push1", "push", factory1);
    Channel pull1("Pull1", "pull", factory1);
    ASSERT_TRUE(push1.Bind(address1));
    ASSERT_TRUE(pull1.Connect(address1));
    Channel push2("Push2", "push", factory2);
    Channel pull2("Pull2", "pull", factory2);
    ASSERT_TRUE(push2.Bind(address2));
    ASSERT_TRUE(pull2.Connect(address2));

    {
        static_cast<char*>(r1ptr)[0] = 97; // a
        static_cast<char*>(static_cast<char*>(r1ptr) + 100)[0] = 98; // b
        static_cast<char*>(r2ptr)[0] = 99; // c
        static_cast<char*>(static_cast<char*>(r2ptr) + 100)[0] = 100; // d

        MessagePtr m1(push1.NewMessage(region1, r1ptr, 100, nullptr));
        MessagePtr m2(push1.NewMessage(region1, static_cast<char*>(r1ptr) + 100, 100, nullptr));
        ASSERT_EQ(push1.Send(m1), 100);
        ASSERT_EQ(push1.Send(m2), 100);

        MessagePtr m3(push2.NewMessage(region2, r2ptr, 100, nullptr));
        MessagePtr m4(push2.NewMessage(region2, static_cast<char*>(r2ptr) + 100, 100, nullptr));
        ASSERT_EQ(push2.Send(m3), 100);
        ASSERT_EQ(push2.Send(m4), 100);
    }

    {
        MessagePtr m1(pull1.NewMessage());
        MessagePtr m2(pull1.NewMessage());
        ASSERT_EQ(pull1.Receive(m1), 100);
        ASSERT_EQ(pull1.Receive(m2), 100);
        ASSERT_EQ(static_cast<char*>(m1->GetData())[0], 'a');
        ASSERT_EQ(static_cast<char*>(m2->GetData())[0], 'b');

        MessagePtr m3(pull2.NewMessage());
        MessagePtr m4(pull2.NewMessage());
        ASSERT_EQ(pull2.Receive(m3), 100);
        ASSERT_EQ(pull2.Receive(m4), 100);
        ASSERT_EQ(static_cast<char*>(m3->GetData())[0], 'c');
        ASSERT_EQ(static_cast<char*>(m4->GetData())[0], 'd');
    }
}

void RegionEventSubscriptions(const string& transport, bool external)
{
    unique_ptr<ShmOwner> shmOwner = nullptr;

    size_t session{tools::UuidHash()};

    constexpr int sSize = 100000000;
    constexpr int r1Size = 1000000;
    constexpr int r2Size = 5000000;
    constexpr uint16_t sId = 0;
    constexpr uint16_t r1id = 100;
    constexpr uint16_t r2id = 101;

    if (external) {
        shmOwner = make_unique<ShmOwner>(
            to_string(session),
            vector<pair<uint16_t, size_t>>{ { sId, sSize } },
            vector<pair<uint16_t, size_t>>{ { r1id, r1Size }, { r2id, r2Size } }
        );
    }

    ProgOptions config;
    test::Configure(config, to_string(session));
    config.SetProperty<size_t>("shm-segment-size", sSize);
    if (external) {
        config.SetProperty<bool>("shm-no-cleanup", true);
        // config.SetProperty<bool>("shm-monitor", false);
    }

    // outlives the factory, which can call the event callback until it is destroyed
    test::Semaphore blocker;
    auto factory = TransportFactory::CreateTransportFactory(transport, tools::Uuid(), &config);

    constexpr int64_t userFlags = 12345;

    {
        fair::mq::RegionConfig r1Cfg;
        if (external) {
            r1Cfg.id = r1id;
            r1Cfg.removeOnDestruction = false;
        }
        auto region1 = factory->CreateUnmanagedRegion(r1Size, [](void*, size_t, void*) {}, r1Cfg);
        void* ptr1 = region1->GetData();
        uint64_t id1 = region1->GetId();
        if (external) {
            ASSERT_EQ(id1, r1id);
        }
        ASSERT_EQ(region1->GetSize(), r1Size);

        fair::mq::RegionConfig r2Cfg;
        r2Cfg.userFlags = userFlags;
        if (external) {
            r2Cfg.id = r2id;
            r2Cfg.removeOnDestruction = false;
        }
        auto region2 = factory->CreateUnmanagedRegion(r2Size, [](void*, size_t, void*) {}, r2Cfg);
        void* ptr2 = region2->GetData();
        uint64_t id2 = region2->GetId();
        if (external) {
            ASSERT_EQ(id2, r2id);
        }
        ASSERT_EQ(region2->GetSize(), r2Size);

        ASSERT_FALSE(factory->SubscribedToRegionEvents());
        factory->SubscribeToRegionEvents([&, id1, id2, ptr1, ptr2](RegionInfo info) {
            LOG(info) << ">>> " << info.event << ": "
                      << (info.managed ? "managed" : "unmanaged")
                      << ", id: " << info.id
                      << ", ptr: " << info.ptr
                      << ", size: " << info.size
                      << ", flags: " << info.flags;
            if (info.event == RegionEvent::created) {
                if (info.id == id1) {
                    EXPECT_EQ(info.size, r1Size);
                    EXPECT_EQ(info.ptr, ptr1);
                    blocker.Signal();
                } else if (info.id == id2) {
                    EXPECT_EQ(info.size, r2Size);
                    EXPECT_EQ(info.ptr, ptr2);
                    if (!external) {
                        EXPECT_EQ(info.flags, userFlags);
                    }
                    blocker.Signal();
                }
            } else if (info.event == RegionEvent::destroyed) {
                if (info.id == id1) {
                    blocker.Signal();
                } else if (info.id == id2) {
                    blocker.Signal();
                }
            }
        });
        ASSERT_TRUE(factory->SubscribedToRegionEvents());

        LOG(info) << "waiting for blockers...";
        ASSERT_TRUE(blocker.Wait());
        LOG(info) << "1 done.";
        ASSERT_TRUE(blocker.Wait());
        LOG(info) << "2 done.";
    }

    if (!external) {
        ASSERT_TRUE(blocker.Wait());
        LOG(info) << "3 done.";
        ASSERT_TRUE(blocker.Wait());
        LOG(info) << "4 done.";
    }
    LOG(info) << "All done.";

    factory->UnsubscribeFromRegionEvents();
    ASSERT_FALSE(factory->SubscribedToRegionEvents());
}

void RegionCallbacks(const string& transport, const string& name)
{
    size_t session(tools::UuidHash());
    test::IpcAddress const address(tools::ToString(name, "_", transport));

    constexpr size_t sSize = 100000000;
    constexpr size_t r1Size = 2000000;
    constexpr size_t r2Size = 3000000;

    ProgOptions config;
    test::Configure(config, to_string(session));
    config.SetProperty<size_t>("shm-segment-size", sSize);

    auto factory = TransportFactory::CreateTransportFactory(transport, tools::Uuid(), &config);

    unique_ptr<int> intPtr1 = make_unique<int>(42);
    unique_ptr<int> intPtr2 = make_unique<int>(43);
    test::Semaphore blocker;

    Channel push("Push", "push", factory);
    ASSERT_TRUE(push.Bind(address));

    Channel pull("Pull", "pull", factory);
    ASSERT_TRUE(pull.Connect(address));

    void* ptr1 = nullptr;
    size_t size1 = 100;
    void* ptr2 = nullptr;
    size_t size2 = 200;

    auto region1 = factory->CreateUnmanagedRegion(r1Size, [&](void* ptr, size_t size, void* hint) {
        EXPECT_EQ(ptr, ptr1);
        EXPECT_EQ(size, size1);
        EXPECT_EQ(hint, intPtr1.get());
        EXPECT_EQ(*static_cast<int*>(hint), 42);
        blocker.Signal();
    });
    ptr1 = region1->GetData();

    auto region2 = factory->CreateUnmanagedRegion(r2Size, [&](const std::vector<RegionBlock>& blocks) {
        EXPECT_EQ(blocks.size(), 1);
        EXPECT_EQ(blocks.at(0).ptr, ptr2);
        EXPECT_EQ(blocks.at(0).size, size2);
        EXPECT_EQ(blocks.at(0).hint, intPtr2.get());
        EXPECT_EQ(*static_cast<int*>(blocks.at(0).hint), 43);
        blocker.Signal();
    });
    ptr2 = region2->GetData();

    {
        MessagePtr msg1out(push.NewMessage(region1, ptr1, size1, intPtr1.get()));
        MessagePtr msg2out(push.NewMessage(region2, ptr2, size2, intPtr2.get()));
        ASSERT_EQ(push.Send(msg1out), size1);
        ASSERT_EQ(push.Send(msg2out), size2);
    }

    {
        MessagePtr msg1in(pull.NewMessage());
        MessagePtr msg2in(pull.NewMessage());
        ASSERT_EQ(pull.Receive(msg1in), size1);
        ASSERT_EQ(pull.Receive(msg2in), size2);
    }

    LOG(info) << "waiting for blockers...";
    ASSERT_TRUE(blocker.Wait());
    LOG(info) << "1 done.";
    ASSERT_TRUE(blocker.Wait());
    LOG(info) << "2 done.";
}

void RegionCallbackCallsTransportDuringDestruction(const string& transport, const string& name)
{
    // The ack callback of a region can run while the region is destroyed (outstanding acks are
    // delivered during the linger period). A callback that calls into the transport must not
    // deadlock the destruction.
    size_t session(tools::UuidHash());
    test::IpcAddress const address(tools::ToString(name, "_", transport));

    ProgOptions config;
    test::Configure(config, to_string(session));

    auto factory = TransportFactory::CreateTransportFactory(transport, tools::Uuid(), &config);

    Channel push("Push", "push", factory);
    ASSERT_TRUE(push.Bind(address));
    Channel pull("Pull", "pull", factory);
    ASSERT_TRUE(pull.Connect(address));

    atomic<int> numCallbacks(0);
    auto region = factory->CreateUnmanagedRegion(1000000, [&](void*, size_t, void*) {
        factory->GetRegionInfo();
        ++numCallbacks;
    });

    {
        MessagePtr msgOut(push.NewMessage(region, region->GetData(), 100, nullptr));
        ASSERT_EQ(push.Send(msgOut), 100);
        MessagePtr msgIn(pull.NewMessage());
        ASSERT_EQ(pull.Receive(msgIn), 100);
    } // the shmem transport sends the ack for this block in a batch, which is still pending here

    region.reset(); // delivers the pending ack, the callback runs

    EXPECT_EQ(numCallbacks, 1);
}

void RegionLockOrder(const string& name)
{
    // One thread creates and destroys regions. Another thread at the same time reads messages from
    // regions of a different peer in the same session, which opens these regions locally. Both
    // paths lock the same mutexes and must lock them in the same order.
    size_t session(tools::UuidHash());
    test::IpcAddress const address(name);
    constexpr int numIterations = 10;

    ProgOptions config;
    test::Configure(config, to_string(session));

    auto factory1 = TransportFactory::CreateTransportFactory("shmem", tools::Uuid(), &config);
    auto factory2 = TransportFactory::CreateTransportFactory("shmem", tools::Uuid(), &config);

    Channel push("Push", "push", factory2);
    ASSERT_TRUE(push.Bind(address));
    Channel pull("Pull", "pull", factory1);
    ASSERT_TRUE(pull.Connect(address));

    vector<UnmanagedRegionPtr> peerRegions;
    for (int i = 0; i < numIterations; ++i) {
        peerRegions.emplace_back(factory2->CreateUnmanagedRegion(10000, [](void*, size_t, void*) {}));
        MessagePtr msg(push.NewMessage(peerRegions.back(), peerRegions.back()->GetData(), 100, nullptr));
        ASSERT_EQ(push.Send(msg), 100);
    }

    test::JoiningThread creator([&] {
        for (int i = 0; i < numIterations; ++i) {
            auto region = factory1->CreateUnmanagedRegion(10000, [](void*, size_t, void*) {});
        }
    });

    for (int i = 0; i < numIterations; ++i) {
        MessagePtr msg(pull.NewMessage());
        ASSERT_EQ(pull.Receive(msg), 100);
        ASSERT_NE(msg->GetData(), nullptr); // opens the peer region in factory1
    }

    creator.Join();
}

// Two devices create the region with the same ID at the same time. One of them
// creates the region, and the other one must open it.
void RegionConcurrentCreation()
{
    constexpr int rounds = 10;

    for (int i = 0; i < rounds; ++i) {
        ProgOptions config;
        test::Configure(config);
        config.SetProperty<bool>("shm-monitor", false);

        fair::mq::RegionConfig rCfg;
        rCfg.id = 100;
        rCfg.removeOnDestruction = false; // the last factory removes the region

        array<shared_ptr<TransportFactory>, 2> factories;
        array<UnmanagedRegionPtr, 2> regions;
        for (auto& factory : factories) {
            factory = TransportFactory::CreateTransportFactory("shmem", tools::Uuid(), &config);
        }

        atomic<int> ready = 0;
        auto create = [&](size_t n) {
            ++ready;
            while (ready < 2) {}
            EXPECT_NO_THROW(regions[n] = factories[n]->CreateUnmanagedRegion(1000000, [](void*, size_t, void*) {}, rCfg));
        };
        thread other(create, 1);
        create(0);
        other.join();

        ASSERT_NE(regions[0], nullptr) << "round " << i;
        ASSERT_NE(regions[1], nullptr) << "round " << i;
    }
}

// A device opens a region while its creator still zeroes it. The creator must
// not overwrite the data of the device.
void RegionOpenDuringZeroing()
{
    constexpr size_t size = 100000000;
    constexpr uint16_t id = 100;

    ProgOptions config;
    auto const session = test::Configure(config);
    config.SetProperty<bool>("shm-monitor", false);

    auto factory1 = TransportFactory::CreateTransportFactory("shmem", tools::Uuid(), &config);
    auto factory2 = TransportFactory::CreateTransportFactory("shmem", tools::Uuid(), &config);

    UnmanagedRegionPtr region1 = nullptr;
    thread creator([&] {
        fair::mq::RegionConfig rCfg;
        rCfg.id = id;
        rCfg.removeOnDestruction = false; // the last factory removes the region
        rCfg.zero = true;
        EXPECT_NO_THROW(region1 = factory1->CreateUnmanagedRegion(size, [](void*, size_t, void*) {}, rCfg));
    });

    auto const name = shmem::MakeShmName(shmem::makeShmIdStr(session), "rg", id);
    bool const present = test::WaitUntil([&] {
        try {
            using namespace boost::interprocess;
            shared_memory_object const object(open_only, name.c_str(), read_only);
            offset_t objectSize = 0;
            return object.get_size(objectSize) && objectSize == static_cast<offset_t>(size);
        } catch (boost::interprocess::interprocess_exception&) {
            return false;
        }
    });

    array<char, 100> data{};
    data.fill('x');
    fair::mq::RegionConfig rCfg;
    rCfg.id = id;
    rCfg.removeOnDestruction = false;
    UnmanagedRegionPtr region2 = nullptr;
    EXPECT_NO_THROW(region2 = factory2->CreateUnmanagedRegion(size, [](void*, size_t, void*) {}, rCfg));
    char* end = nullptr;
    if (region2) {
        end = static_cast<char*>(region2->GetData()) + size - data.size();
        copy(data.begin(), data.end(), end);
    }
    creator.join();

    ASSERT_TRUE(present);
    ASSERT_NE(region1, nullptr);
    ASSERT_NE(region2, nullptr);
    EXPECT_TRUE(equal(data.begin(), data.end(), end)) << "the creator overwrote the data";
}

TEST(RegionsSizeMismatch, shmem)
{
    RegionsSizeMismatch();
}

using Regions = test::TransportTest;

TEST_P(Regions, Cache)
{
    RegionsCache(GetParam().transport, "region_cache");
}

TEST_P(Regions, EventSubscriptions)
{
    RegionEventSubscriptions(GetParam().transport, false);
}

TEST_P(Regions, Callbacks)
{
    RegionCallbacks(GetParam().transport, "region_callbacks");
}

TEST_P(Regions, CallbackDuringDestruction)
{
    RegionCallbackCallsTransportDuringDestruction(GetParam().transport, "region_callback_during_destruction");
}

INSTANTIATE_TEST_SUITE_P(, Regions, test::BasicTransports(), test::TransportParamName());

TEST(LockOrder, shmem)
{
    RegionLockOrder("region_lock_order");
}

TEST(ConcurrentCreation, shmem)
{
    RegionConcurrentCreation();
}

TEST(OpenDuringZeroing, shmem)
{
    RegionOpenDuringZeroing();
}

TEST(EventSubscriptionsExternalRegion, shmem)
{
    RegionEventSubscriptions("shmem", true);
}

} // namespace
