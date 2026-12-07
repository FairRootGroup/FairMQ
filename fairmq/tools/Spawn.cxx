/********************************************************************************
 *    Copyright (C) 2026 GSI Helmholtzzentrum fuer Schwerionenforschung GmbH    *
 *                                                                              *
 *              This software is distributed under the terms of the             *
 *              GNU Lesser General Public Licence (LGPL) version 3,             *
 *                  copied verbatim in the file "LICENSE"                       *
 ********************************************************************************/

#include <fairmq/tools/Spawn.h>

#include <cerrno>
#include <csignal>       // sigset_t
#include <fcntl.h>       // O_CLOEXEC, fcntl
#include <spawn.h>       // posix_spawnp
#include <stdexcept>
#include <sys/stat.h>    // stat
#include <sys/wait.h>    // waitpid
#include <system_error>
#include <thread>
#include <unistd.h>      // pipe, close, access

extern char** environ;

namespace fair::mq::tools
{

namespace
{

/// Throw std::system_error if rc (an errno value) is not 0
void Check(int rc, const char* what)
{
    if (rc != 0) {
        throw std::system_error(rc, std::system_category(), what);
    }
}

/// Owns a posix_spawn_file_actions_t
class FileActions
{
  public:
    FileActions() { Check(posix_spawn_file_actions_init(&fActions), "posix_spawn_file_actions_init"); }
    FileActions(const FileActions&) = delete;
    FileActions& operator=(const FileActions&) = delete;
    FileActions(FileActions&&) = delete;
    FileActions& operator=(FileActions&&) = delete;
    ~FileActions() { posix_spawn_file_actions_destroy(&fActions); }

    /// In the child, make fd the descriptor target. -1 keeps target as it is.
    void Dup2(int fd, int target)
    {
        if (fd >= 0) {
            // dup2() clears the close-on-exec flag of the new descriptor
            Check(posix_spawn_file_actions_adddup2(&fActions, fd, target), "posix_spawn_file_actions_adddup2");
        }
    }
    const posix_spawn_file_actions_t* Get() const { return &fActions; }

  private:
    posix_spawn_file_actions_t fActions{};
};

/// Owns a posix_spawnattr_t
class Attributes
{
  public:
    Attributes() { Check(posix_spawnattr_init(&fAttr), "posix_spawnattr_init"); }
    Attributes(const Attributes&) = delete;
    Attributes& operator=(const Attributes&) = delete;
    Attributes(Attributes&&) = delete;
    Attributes& operator=(Attributes&&) = delete;
    ~Attributes() { posix_spawnattr_destroy(&fAttr); }

    /// An empty signal mask, and the default action for each signal: a signal
    /// that this process ignores, for example SIGPIPE, is not ignored in the
    /// child
    void ResetSignals()
    {
        sigset_t noSignals;
        sigemptyset(&noSignals);
        Check(posix_spawnattr_setsigmask(&fAttr, &noSignals), "posix_spawnattr_setsigmask");
        sigset_t allSignals;
        sigfillset(&allSignals);
        sigdelset(&allSignals, SIGKILL);   // these two have no action to set
        sigdelset(&allSignals, SIGSTOP);
        Check(posix_spawnattr_setsigdefault(&fAttr, &allSignals), "posix_spawnattr_setsigdefault");
        // One call: a second posix_spawnattr_setflags() replaces the flags
        Check(posix_spawnattr_setflags(&fAttr, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF),
              "posix_spawnattr_setflags");
    }
    const posix_spawnattr_t* Get() const { return &fAttr; }

  private:
    posix_spawnattr_t fAttr{};
};

/// Move a descriptor 0, 1 or 2 to the lowest free number from 3, with the
/// close-on-exec flag. In the child, a dup2() from a descriptor to the same
/// number does nothing, and only glibc 2.29 and later then clear the
/// close-on-exec flag (glibc bug 23640): the child would get no stream.
int AboveStdIO(int fd)
{
    if (fd > STDERR_FILENO) {
        return fd;
    }
    int const moved = fcntl(fd, F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
    int const error = errno;
    close(fd);
    if (moved < 0) {
        throw std::system_error(error, std::system_category(), "fcntl(F_DUPFD_CLOEXEC)");
    }
    return moved;
}

} // namespace

void FileDescriptor::Close()
{
    if (fFd >= 0) {
        close(fFd);
        fFd = -1;
    }
}

Pipe MakePipe()
{
    int fds[2];
#ifdef __linux__
    if (pipe2(fds, O_CLOEXEC) != 0) {
        throw std::system_error(errno, std::system_category(), "pipe2");
    }
#else
    // no pipe2() on macOS: a concurrent fork() can get the ends before fcntl()
    if (pipe(fds) != 0) {
        throw std::system_error(errno, std::system_category(), "pipe");
    }
    fcntl(fds[0], F_SETFD, FD_CLOEXEC);
    fcntl(fds[1], F_SETFD, FD_CLOEXEC);
#endif
    Pipe result{FileDescriptor(fds[0]), FileDescriptor(fds[1])};
    result.read = FileDescriptor(AboveStdIO(result.read.Release()));
    result.write = FileDescriptor(AboveStdIO(result.write.Release()));
    return result;
}

std::string FindExecutable(const std::string& name, const std::string& path)
{
    if (path.empty()) {
        return {};   // no directories: do not search the current directory
    }
    std::string::size_type begin = 0;
    while (begin <= path.size()) {
        auto end = path.find(':', begin);
        if (end == std::string::npos) {
            end = path.size();
        }
        std::string const dir(path, begin, end - begin);
        auto const candidate = (dir.empty() ? std::string(".") : dir) + "/" + name;
        struct stat info{};
        if (stat(candidate.c_str(), &info) == 0 && S_ISREG(info.st_mode)
            && access(candidate.c_str(), X_OK) == 0) {
            return candidate;
        }
        begin = end + 1;
    }
    return {};
}

pid_t Spawn(const std::vector<std::string>& args, StdIO stdio)
{
    if (args.empty()) {
        throw std::invalid_argument("fair::mq::tools::Spawn: no program");
    }
    // posix_spawnp() takes char* const argv[], but does not change the strings
    std::vector<std::string> argStrings(args);
    std::vector<char*> argv;
    argv.reserve(argStrings.size() + 1);
    for (auto& arg : argStrings) {
        argv.push_back(arg.data());
    }
    argv.push_back(nullptr);

    FileActions actions;
    actions.Dup2(stdio.in, STDIN_FILENO);
    actions.Dup2(stdio.out, STDOUT_FILENO);
    actions.Dup2(stdio.err, STDERR_FILENO);
    Attributes attr;
    attr.ResetSignals();

    pid_t pid = -1;
    if (int const rc = posix_spawnp(&pid, argv[0], actions.Get(), attr.Get(), argv.data(), environ);
        rc != 0) {
        throw std::system_error(rc, std::system_category(), "cannot start '" + args[0] + "'");
    }
    return pid;
}

namespace
{

/// waitpid() with a retry on EINTR
pid_t WaitPid(pid_t pid, int& status, int options)
{
    pid_t rc = -1;
    while ((rc = waitpid(pid, &status, options)) < 0) {
        if (errno != EINTR) {
            throw std::system_error(errno, std::system_category(), "waitpid");
        }
    }
    return rc;
}

int ExitCode(int status)
{
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status)) {
        return WTERMSIG(status);
    }
    return status;
}

} // namespace

int Wait(pid_t pid)
{
    int status = 0;
    WaitPid(pid, status, 0);
    return ExitCode(status);
}

bool TryWait(pid_t pid, int& exitCode)
{
    int status = 0;
    if (WaitPid(pid, status, WNOHANG) == 0) {
        return false;
    }
    exitCode = ExitCode(status);
    return true;
}

pid_t SpawnDetached(const std::vector<std::string>& args, StdIO stdio)
{
    pid_t const pid = Spawn(args, stdio);
    std::thread([pid] {
        try {
            Wait(pid);
        } catch (...) {   // NOLINT(bugprone-empty-catch): nobody to report to
        }
    }).detach();
    return pid;
}

Child::~Child()
{
    if (!fCollected) {
        kill(fPid, SIGKILL);
        try {
            tools::Wait(fPid);
        } catch (...) {   // NOLINT(bugprone-empty-catch): a destructor must not throw
        }
    }
}

int Child::Wait()
{
    int const exitCode = tools::Wait(fPid);
    fCollected = true;
    return exitCode;
}

bool Child::TryWait(int& exitCode)
{
    fCollected = tools::TryWait(fPid, exitCode);
    return fCollected;
}

} // namespace fair::mq::tools
