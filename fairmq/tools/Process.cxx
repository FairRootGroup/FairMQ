/********************************************************************************
 * Copyright (C) 2017-2026 GSI Helmholtzzentrum fuer Schwerionenforschung GmbH  *
 *                                                                              *
 *              This software is distributed under the terms of the             *
 *              GNU Lesser General Public Licence (LGPL) version 3,             *
 *                  copied verbatim in the file "LICENSE"                       *
 ********************************************************************************/

#include <fairmq/tools/Process.h>
#include <fairmq/tools/Spawn.h>
#include <fairmq/tools/Strings.h>

#include <boost/asio.hpp>
#include <chrono>
#include <csignal>   // kill, signals
#include <iostream>
#include <mutex>
#include <pthread.h>   // pthread_sigmask
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace std;
namespace ba = boost::asio;
namespace bs = boost::system;

namespace
{

/// Blocks SIGPIPE in the calling thread while the object lives. A write to
/// the stdin of a child that has exited then fails with EPIPE, and SIGPIPE
/// does not end this process. The destructor discards a SIGPIPE that the
/// block held back.
class SigPipeBlock
{
  public:
    SigPipeBlock()
    {
        sigemptyset(&fSigPipe);
        sigaddset(&fSigPipe, SIGPIPE);
        pthread_sigmask(SIG_BLOCK, &fSigPipe, &fOld);
    }
    SigPipeBlock(const SigPipeBlock&) = delete;
    SigPipeBlock& operator=(const SigPipeBlock&) = delete;
    SigPipeBlock(SigPipeBlock&&) = delete;
    SigPipeBlock& operator=(SigPipeBlock&&) = delete;
    ~SigPipeBlock()
    {
        sigset_t pending;
        if (!sigismember(&fOld, SIGPIPE) && sigpending(&pending) == 0 && sigismember(&pending, SIGPIPE)) {
            int sig = 0;
            sigwait(&fSigPipe, &sig);
        }
        pthread_sigmask(SIG_SETMASK, &fOld, nullptr);
    }

  private:
    sigset_t fSigPipe{};
    sigset_t fOld{};
};

} // namespace

class LinePrinter
{
  public:
    LinePrinter(stringstream& out, string prefix)
        : fOut(out)
        , fPrefix(std::move(prefix))
    {}

    // prints line with prefix on both cout and output stream
    void Print(const string& line)
    {
        // Serialize: the standard allows concurrent insertion on std::cout,
        // but libstdc++ maintains the formatted-output state (e.g.
        // ios_base::width) with plain reads and writes that constitute data
        // races; the lock also keeps whole lines from interleaving.
        static mutex sCoutMutex;
        {
            lock_guard<mutex> lock(sCoutMutex);
            cout << fair::mq::tools::ToString(fPrefix, line, "\n") << flush;
        }
        fOut << fPrefix << line << endl;
    }

  private:
    stringstream& fOut;
    const string fPrefix;
};

namespace
{

/// Split a command line into arguments at spaces. Double quotes group spaces
/// into one argument and are removed, \" is a literal double quote. There is
/// no other shell syntax.
vector<string> SplitCommandLine(const string& cmd)
{
    vector<string> args;
    string arg;
    bool inArg = false;
    bool quoted = false;
    for (size_t i = 0; i < cmd.size(); ++i) {
        char const c = cmd[i];
        if (c == '\\' && i + 1 < cmd.size() && cmd[i + 1] == '"') {
            arg += '"';
            inArg = true;
            ++i;
        } else if (c == '"') {
            quoted = !quoted;
            inArg = true;
        } else if (c == ' ' && !quoted) {
            if (inArg) {
                args.push_back(std::move(arg));
                arg.clear();
                inArg = false;
            }
        } else {
            arg += c;
            inArg = true;
        }
    }
    if (inArg) {
        args.push_back(std::move(arg));
    }
    return args;
}

} // namespace

namespace fair::mq::tools
{

execute_result execute(const string& cmd, const string& prefix, const string& input, int sig)
{
    return execute(cmd, prefix, input, sig, chrono::milliseconds::zero());
}

execute_result execute(const string& cmd,
                       const string& prefix,
                       const string& input,
                       int sig,
                       chrono::milliseconds timeout)
{
    execute_result result;
    stringstream out;

    LinePrinter p(out, prefix);

    p.Print(cmd);

    ba::io_context ioc;

    // containers for std_in
    ba::const_buffer inputBuffer(ba::buffer(input));
    // containers for std_out
    ba::streambuf outputBuffer;
    // containers for std_err
    ba::streambuf errorBuffer;

    const string delimiter = "\n";
    ba::steady_timer inputTimer(ioc);
    inputTimer.expires_after(std::chrono::milliseconds(1000)); // NOLINT
    ba::steady_timer signalTimer(ioc);
    signalTimer.expires_after(std::chrono::milliseconds(2000)); // NOLINT

    // child process
    Pipe stdinPipe = MakePipe();
    Pipe stdoutPipe = MakePipe();
    Pipe stderrPipe = MakePipe();
    // If an exception leaves this function, the destructor kills and collects
    // the child
    Child child(Spawn(SplitCommandLine(cmd), {stdinPipe.read.Get(), stdoutPipe.write.Get(), stderrPipe.write.Get()}));
    pid_t const pid = child.Pid();
    // Close the ends of the child in this process: then the output pipes get
    // EOF when the child exits
    stdinPipe.read.Close();
    stdoutPipe.write.Close();
    stderrPipe.write.Close();
    // Give each descriptor to Asio only after the constructor succeeded: else
    // the Pipe still closes it
    ba::posix::stream_descriptor inputPipe(ioc, stdinPipe.write.Get());
    stdinPipe.write.Release();
    ba::posix::stream_descriptor outputPipe(ioc, stdoutPipe.read.Get());
    stdoutPipe.read.Release();
    ba::posix::stream_descriptor errorPipe(ioc, stderrPipe.read.Get());
    stderrPipe.read.Release();
    p.Print(ToString("fair::mq::tools::execute: pid: ", pid));

    // kill the child when the deadline expires; cancel the deadline when both
    // output pipes are closed. The child can still run then: see below.
    auto const deadline = chrono::steady_clock::now() + timeout;
    bool timedOut = false;
    auto const killAtTimeout = [&]() {
        p.Print(ToString("fair::mq::tools::execute: timeout after ", timeout.count(), " ms, killing pid ", pid));
        kill(pid, SIGKILL);
        timedOut = true;
    };
    ba::steady_timer deadlineTimer(ioc);
    int openPipes = 2;
    auto onPipeClosed = [&]() {
        if (--openPipes == 0) {
            deadlineTimer.cancel();
        }
    };
    if (timeout > chrono::milliseconds::zero()) {
        deadlineTimer.expires_after(timeout);
        deadlineTimer.async_wait([&](const bs::error_code& ec) {
            if (!ec) {
                killAtTimeout();
                // A grandchild can keep the pipes open after the child is
                // killed: do not wait for them
                bs::error_code ignore;
                inputPipe.close(ignore);
                outputPipe.close(ignore);
                errorPipe.close(ignore);
                inputTimer.cancel();
                signalTimer.cancel();
            }
        });
    }

    // handle std_in with a delay
    if (!input.empty()) {
        inputTimer.async_wait([&](const bs::error_code& ec1) {
            if (!ec1) {
                ba::async_write(inputPipe, inputBuffer, [&](const bs::error_code& ec2, size_t /* n */) {
                    if (!ec2) {
                        // inputPipe.async_close();
                    } else if (ec2 != ba::error::operation_aborted) {
                        p.Print(ToString("error in boost::asio::async_write: ", ec2.message()));
                    }
                });
            } else if (ec1 != ba::error::operation_aborted) {
                p.Print(ToString("error in boost::asio::deadline_timer.async_wait: ", ec1.message()));
            }
        });
    }

    if (sig != -1) {
        signalTimer.async_wait([&](const bs::error_code& ec1) {
            if (!ec1) {
                kill(pid, sig);
            } else if (ec1 != ba::error::operation_aborted) {
                p.Print(ToString("error in boost::asio::deadline_timer.async_wait: ", ec1.message()));
            }
        });
    }

    // At the end of the output, print the rest of the buffer: a last line
    // without a newline
    auto const printRest = [&](ba::streambuf& buffer, const string& linePrefix) {
        if (buffer.size() > 0) {
            istream is(&buffer);
            string line;
            getline(is, line);
            p.Print(linePrefix + line);
        }
    };

    // handle std_out line by line
    function<void(const bs::error_code&, size_t)> onStdOut = [&](const bs::error_code& ec, size_t /* n */) {
        if (!ec) {
            istream is(&outputBuffer);
            string line;
            getline(is, line);

            p.Print(line);

            ba::async_read_until(outputPipe, outputBuffer, delimiter, onStdOut);
        } else {
            printRest(outputBuffer, "");
            if (ec != ba::error::eof && ec != ba::error::operation_aborted) {
                p.Print(ec.message());
            }
            onPipeClosed();
        }
    };
    ba::async_read_until(outputPipe, outputBuffer, delimiter, onStdOut);

    // handle std_err line by line
    function<void(const bs::error_code&, size_t)> onStdErr = [&](const bs::error_code& ec, size_t /* n */) {
        if (!ec) {
            istream is(&errorBuffer);
            string line;
            getline(is, line);

            p.Print(ToString("error: ", line));

            ba::async_read_until(errorPipe, errorBuffer, delimiter, onStdErr);
        } else {
            printRest(errorBuffer, "error: ");
            if (ec != ba::error::eof && ec != ba::error::operation_aborted) {
                p.Print(ec.message());
            }
            onPipeClosed();
        }
    };
    ba::async_read_until(errorPipe, errorBuffer, delimiter, onStdErr);

    {
        SigPipeBlock const block;
        ioc.run();
    }

    // Both output pipes are closed. With a timeout, the child can still run: it
    // can close its output before it exits. Kill it at the deadline.
    if (timeout > chrono::milliseconds::zero() && !timedOut) {
        int exitCode = 0;
        while (!child.TryWait(exitCode)) {
            if (chrono::steady_clock::now() >= deadline) {
                killAtTimeout();
                exitCode = child.Wait();
                break;
            }
            this_thread::sleep_for(chrono::milliseconds(10)); // NOLINT
        }
        result.exit_code = exitCode;
    } else {
        result.exit_code = child.Wait();
    }

    p.Print(ToString("fair::mq::tools::execute: exit code: ", result.exit_code));
    result.console_out = out.str();

    return result;
}

} // namespace fair::mq::tools
