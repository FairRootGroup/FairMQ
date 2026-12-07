/********************************************************************************
 *    Copyright (C) 2026 GSI Helmholtzzentrum fuer Schwerionenforschung GmbH    *
 *                                                                              *
 *              This software is distributed under the terms of the             *
 *              GNU Lesser General Public Licence (LGPL) version 3,             *
 *                  copied verbatim in the file "LICENSE"                       *
 ********************************************************************************/

#ifndef FAIR_MQ_TOOLS_SPAWN_H
#define FAIR_MQ_TOOLS_SPAWN_H

#include <string>
#include <sys/types.h>   // pid_t
#include <utility>
#include <vector>

// Internal header: not installed. A C++ interface to posix_spawn(), pipes and
// waitpid(), for the code in FairMQ that starts child processes.

namespace fair::mq::tools
{

/// A file descriptor that the object owns: it closes it on destruction.
class FileDescriptor
{
  public:
    FileDescriptor() = default;
    explicit FileDescriptor(int fd)
        : fFd(fd)
    {}
    FileDescriptor(const FileDescriptor&) = delete;
    FileDescriptor& operator=(const FileDescriptor&) = delete;
    FileDescriptor(FileDescriptor&& other) noexcept
        : fFd(std::exchange(other.fFd, -1))
    {}
    FileDescriptor& operator=(FileDescriptor&& other) noexcept
    {
        if (this != &other) {
            Close();
            fFd = std::exchange(other.fFd, -1);
        }
        return *this;
    }
    ~FileDescriptor() { Close(); }

    /// The descriptor, or -1. The object still owns it.
    int Get() const { return fFd; }
    /// Give up the ownership and return the descriptor.
    int Release() { return std::exchange(fFd, -1); }
    void Close();

  private:
    int fFd = -1;
};

/// The two ends of a pipe
struct Pipe
{
    FileDescriptor read;
    FileDescriptor write;
};

/// Make a pipe with the close-on-exec flag on both ends. Thus a child that
/// another thread starts at the same time does not get the ends. The ends are
/// never the descriptors 0, 1 or 2, also when this process closed one of
/// them: Spawn() can then give each end to a standard stream of the child.
/// @throws std::system_error
Pipe MakePipe();

/// Search an executable file name in a colon-separated list of directories.
/// An empty entry is the current directory, as for execvp(). An empty list has
/// no directories.
/// @return The path of the first match, or an empty string
std::string FindExecutable(const std::string& name, const std::string& path);

/// Standard streams of a child. -1 means: the child gets the stream of this
/// process.
struct StdIO
{
    int in = -1;
    int out = -1;
    int err = -1;
};

/// Start a program in a child process with posix_spawnp().
///
/// args[0] is the program: a name without a slash is searched in $PATH, as
/// for execvp(). The child gets the environment of this process, an empty
/// signal mask and the default action for each signal, also for a signal that
/// this process ignores. Each file descriptor of this process with the
/// close-on-exec flag is closed in the child.
///
/// The caller must collect the child with Wait(), or the child stays a zombie
/// after it exits until this process exits.
///
/// @return The process id of the child
/// @throws std::invalid_argument if args is empty
/// @throws std::system_error if the child cannot start, for example if the
///         program is not found
pid_t Spawn(const std::vector<std::string>& args, StdIO stdio = {});

/// Wait until the child stops.
/// @return The exit status of the child, or the number of the signal that
///         terminated it
/// @throws std::system_error
int Wait(pid_t pid);

/// Collect the child if it has stopped, but do not wait.
/// @return true and the exit code as for Wait() if the child has stopped,
///         false if it still runs
/// @throws std::system_error
bool TryWait(pid_t pid, int& exitCode);

/// Start a program as Spawn() does, and collect the child in a detached thread
/// when it exits. Use it for a child that this process does not wait for:
/// else the child stays a zombie until this process exits.
/// @return The process id of the child
/// @throws as Spawn()
pid_t SpawnDetached(const std::vector<std::string>& args, StdIO stdio = {});

/// A child process that the object owns. If the owner did not collect the
/// child with Wait() or TryWait(), the destructor kills the child with SIGKILL
/// and collects it. Thus an exception does not leave a running child or a
/// zombie.
class Child
{
  public:
    explicit Child(pid_t pid)
        : fPid(pid)
    {}
    Child(const Child&) = delete;
    Child& operator=(const Child&) = delete;
    Child(Child&&) = delete;
    Child& operator=(Child&&) = delete;
    ~Child();

    pid_t Pid() const { return fPid; }
    /// As tools::Wait()
    int Wait();
    /// As tools::TryWait()
    bool TryWait(int& exitCode);

  private:
    pid_t fPid;
    bool fCollected = false;
};

} // namespace fair::mq::tools

#endif /* FAIR_MQ_TOOLS_SPAWN_H */
