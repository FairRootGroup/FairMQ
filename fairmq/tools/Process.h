/********************************************************************************
 *    Copyright (C) 2017 GSI Helmholtzzentrum fuer Schwerionenforschung GmbH    *
 *                                                                              *
 *              This software is distributed under the terms of the             *
 *              GNU Lesser General Public Licence (LGPL) version 3,             *
 *                  copied verbatim in the file "LICENSE"                       *
 ********************************************************************************/

#ifndef FAIR_MQ_TOOLS_PROCESS_H
#define FAIR_MQ_TOOLS_PROCESS_H

#include <chrono>
#include <string>

namespace fair::mq::tools
{

/**
 * Result type for execute function. Holds captured stdout output and exit code.
 */
struct execute_result
{
    std::string console_out;
    int exit_code;
};

/**
 * Execute given command in forked process and capture stdout output
 * and exit code.
 *
 * @param[in] cmd Command to execute. It is split into arguments at spaces;
 *                double quotes group spaces into one argument, \" is a literal
 *                double quote. No other shell syntax. An executable name
 *                without a slash is searched in $PATH.
 * @param[in] prefix How to prefix each captured output line with
 * @param[in] input Data which is sent to stdin of the child process
 * @return Captured stdout output and exit code
 * @throws std::system_error if the child process cannot be started
 * @throws std::invalid_argument if cmd has no program
 */
execute_result execute(const std::string& cmd,
                       const std::string& prefix = "",
                       const std::string& input = "",
                       int sig = -1);

/**
 * Same as above, but kill the child process (SIGKILL) if it runs longer than
 * timeout. A timeout of zero means no limit.
 */
execute_result execute(const std::string& cmd,
                       const std::string& prefix,
                       const std::string& input,
                       int sig,
                       std::chrono::milliseconds timeout);

} // namespace fair::mq::tools

#endif /* FAIR_MQ_TOOLS_PROCESS_H */
