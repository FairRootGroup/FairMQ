/********************************************************************************
 * Copyright (C) 2021-2026 GSI Helmholtzzentrum fuer Schwerionenforschung GmbH  *
 *                                                                              *
 *              This software is distributed under the terms of the             *
 *              GNU Lesser General Public Licence (LGPL) version 3,             *
 *                  copied verbatim in the file "LICENSE"                       *
 ********************************************************************************/

#include "Manager.h"
#include "TransportFactory.h"

#include <fairmq/tools/Spawn.h>

#include <fairlogger/Logger.h>

#include <cstdlib>
#include <string>
#include <system_error>
#include <vector>

namespace fair::mq::shmem {

bool Manager::SpawnShmMonitor(const std::string& id)
{
    std::string const fairmq_path_key("FAIRMQ_PATH");
    std::string const shmmonitor_exe_name("fairmq-shmmonitor");
    std::string const shmmonitor_verbose_key("FAIRMQ_SHMMONITOR_VERBOSE");

    // Search $FAIRMQ_PATH first, then $PATH
    std::string path;
    if (auto const fairmq_path = std::getenv(fairmq_path_key.c_str())) {
        path = fairmq_path;
    }
    if (auto const system_path = std::getenv("PATH")) {
        path += (path.empty() ? "" : ":") + std::string(system_path);
    }

    auto const exe(tools::FindExecutable(shmmonitor_exe_name, path));
    if (exe.empty()) {
        LOG(warn) << "could not find " << shmmonitor_exe_name << " in \"$" << fairmq_path_key
                  << ":$PATH\"";
        return false;
    }

    std::vector<std::string> args{exe, "-x", "-m", "--shmid", id, "-d", "-t", "2000"};
    // TODO Move this to fairmq-shmmonitor itself ?
    if (auto const verbose = std::getenv(shmmonitor_verbose_key.c_str());
        verbose && std::string(verbose) == "true") {
        args.emplace_back("--verbose");
    }

    // The monitor inherits the environment. With -d it starts the daemon in a
    // new process and exits at once. Collect it in a detached thread: else it
    // stays a zombie of this process. Without the new process, for example if
    // this process has pid 1, the thread waits until the monitor exits.
    try {
        tools::SpawnDetached(args);
    } catch (std::system_error const& e) {
        LOG(warn) << "could not start " << exe << ": " << e.what();
        return false;
    }

    return true;
}

char* GetDataAddressFromHandle(fair::mq::TransportFactory& factory, const MetaHeader& meta)
{
    if (factory.GetType() != fair::mq::Transport::SHM) {
        throw SharedMemoryError("GetDataAddressFromHandle called on a non-shmem transport");
    }
    return static_cast<TransportFactory&>(factory).GetDataAddressFromHandle(meta);
}

}   // namespace fair::mq::shmem
