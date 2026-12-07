/********************************************************************************
 *    Copyright (C) 2026 GSI Helmholtzzentrum fuer Schwerionenforschung GmbH    *
 *                                                                              *
 *              This software is distributed under the terms of the             *
 *              GNU Lesser General Public Licence (LGPL) version 3,             *
 *                  copied verbatim in the file "LICENSE"                       *
 ********************************************************************************/

#include <fairmq/tools/Spawn.h>

#include <gtest/gtest.h>

#include <cerrno>
#include <chrono>
#include <csignal>
#include <fcntl.h>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <unistd.h>

namespace
{

using namespace std;
using namespace fair::mq::tools;

TEST(Spawn, ExitCode)
{
    EXPECT_EQ(Wait(Spawn({"sh", "-c", "exit 3"})), 3);
}

TEST(Spawn, ExecutableWithPath)
{
    EXPECT_EQ(Wait(Spawn({"/bin/sh", "-c", "exit 4"})), 4);
}

TEST(Spawn, Signal)
{
    auto const pid = Spawn({"sleep", "30"});
    ASSERT_EQ(kill(pid, SIGTERM), 0);
    EXPECT_EQ(Wait(pid), SIGTERM);
}

TEST(Spawn, UnknownExecutable)
{
    EXPECT_THROW(Spawn({"fairmq-test-no-such-executable"}), system_error);
}

TEST(Spawn, NoProgram)
{
    EXPECT_THROW(Spawn({}), invalid_argument);
}

TEST(Spawn, StdIO)
{
    Pipe in = MakePipe();
    Pipe out = MakePipe();
    auto const pid = Spawn({"cat"}, {in.read.Get(), out.write.Get(), -1});
    // the ends of the child, closed in this process: the output pipe gets EOF
    // when the child exits
    in.read.Close();
    out.write.Close();

    string const text("through the child\n");
    ASSERT_EQ(write(in.write.Get(), text.data(), text.size()), static_cast<ssize_t>(text.size()));
    in.write.Close();   // EOF for cat

    string received;
    char buffer[64];
    ssize_t n = 0;
    while ((n = read(out.read.Get(), buffer, sizeof(buffer))) > 0) {
        received.append(buffer, static_cast<size_t>(n));
    }
    EXPECT_EQ(received, text);
    EXPECT_EQ(Wait(pid), 0);
}

TEST(Spawn, IgnoredSignalIsResetInChild)
{
    // An ignored signal stays ignored after exec(): Spawn() must reset it
    auto const old = signal(SIGPIPE, SIG_IGN);   // NOLINT
    ASSERT_NE(old, SIG_ERR);
    pid_t pid = -1;
    try {
        pid = Spawn({"sh", "-c", "kill -s PIPE $$; exit 0"});
    } catch (...) {
        signal(SIGPIPE, old);   // NOLINT
        throw;
    }
    signal(SIGPIPE, old);   // NOLINT
    EXPECT_EQ(Wait(pid), SIGPIPE);
}


TEST(Spawn, PipeEndsAreAboveStdIO)
{
    // With descriptor 0 closed, pipe() gives 0 to the next pipe end
    int const savedStdin = dup(STDIN_FILENO);
    ASSERT_NE(savedStdin, -1);
    close(STDIN_FILENO);
    int readEnd = -1;
    int writeEnd = -1;
    {
        Pipe const pipe = MakePipe();
        readEnd = pipe.read.Get();
        writeEnd = pipe.write.Get();
    }
    dup2(savedStdin, STDIN_FILENO);
    close(savedStdin);
    EXPECT_GT(readEnd, STDERR_FILENO);
    EXPECT_GT(writeEnd, STDERR_FILENO);
}


TEST(Spawn, PipeEndOnStdIOOfChild)
{
    // A pipe end that MakePipe() moved up still gets to the child
    Pipe out = MakePipe();
    int const savedStdin = dup(STDIN_FILENO);
    ASSERT_NE(savedStdin, -1);
    close(STDIN_FILENO);
    Pipe in = MakePipe();
    pid_t pid = -1;
    try {
        pid = Spawn({"cat"}, {in.read.Get(), out.write.Get(), -1});
    } catch (...) {
        dup2(savedStdin, STDIN_FILENO);
        close(savedStdin);
        throw;
    }
    in.read.Close();
    out.write.Close();
    dup2(savedStdin, STDIN_FILENO);
    close(savedStdin);

    string const text("through the child\n");
    ASSERT_EQ(write(in.write.Get(), text.data(), text.size()), static_cast<ssize_t>(text.size()));
    in.write.Close();   // EOF for cat
    string received;
    char buffer[64];
    ssize_t n = 0;
    while ((n = read(out.read.Get(), buffer, sizeof(buffer))) > 0) {
        received.append(buffer, static_cast<size_t>(n));
    }
    EXPECT_EQ(received, text);
    EXPECT_EQ(Wait(pid), 0);
}


TEST(Spawn, ChildKillsAndCollects)
{
    pid_t pid = -1;
    {
        Child const child(Spawn({"sleep", "30"}));
        pid = child.Pid();
    }
    // no process and no zombie: kill() succeeds for a zombie
    EXPECT_EQ(kill(pid, 0), -1);
    EXPECT_EQ(errno, ESRCH);
}


TEST(Spawn, ChildWait)
{
    Child child(Spawn({"sh", "-c", "exit 5"}));
    EXPECT_EQ(child.Wait(), 5);
}


TEST(Spawn, SpawnDetachedCollects)
{
    auto const pid = SpawnDetached({"true"});
    auto const end = chrono::steady_clock::now() + chrono::seconds(10);
    while (kill(pid, 0) == 0 && chrono::steady_clock::now() < end) {
        this_thread::sleep_for(chrono::milliseconds(10));
    }
    // no process and no zombie
    EXPECT_EQ(kill(pid, 0), -1);
    EXPECT_EQ(errno, ESRCH);
}


TEST(Spawn, PipeIsCloseOnExec)
{
    Pipe const pipe = MakePipe();
    EXPECT_NE(fcntl(pipe.read.Get(), F_GETFD) & FD_CLOEXEC, 0);
    EXPECT_NE(fcntl(pipe.write.Get(), F_GETFD) & FD_CLOEXEC, 0);
}

TEST(Spawn, FileDescriptorOwnership)
{
    Pipe pipe = MakePipe();
    int const fd = pipe.read.Get();
    FileDescriptor moved(std::move(pipe.read));
    EXPECT_EQ(pipe.read.Get(), -1);
    EXPECT_EQ(moved.Get(), fd);
    moved.Close();
    EXPECT_EQ(moved.Get(), -1);
    EXPECT_EQ(fcntl(fd, F_GETFD), -1);   // closed
}

TEST(Spawn, FindExecutable)
{
    EXPECT_EQ(FindExecutable("sh", "/fairmq-test-no-such-dir:/bin"), "/bin/sh");
    EXPECT_EQ(FindExecutable("fairmq-test-no-such-executable", "/bin:/usr/bin"), "");
    EXPECT_EQ(FindExecutable("sh", ""), "");
    // a directory is not an executable file
    EXPECT_EQ(FindExecutable("bin", "/"), "");
}

TEST(Spawn, FindExecutableInCurrentDirectory)
{
    // an executable file in the current directory
    string const name("fairmq-test-find-executable-" + to_string(getpid()));
    int const fd = open(name.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0700);   // NOLINT
    ASSERT_NE(fd, -1);
    close(fd);
    // an empty entry is the current directory, an empty list has no entries
    EXPECT_EQ(FindExecutable(name, "/fairmq-test-no-such-dir:"), "./" + name);
    EXPECT_EQ(FindExecutable(name, ""), "");
    unlink(name.c_str());
}

} // namespace
