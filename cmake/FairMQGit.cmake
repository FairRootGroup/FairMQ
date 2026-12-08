################################################################################
# Copyright (C) 2026 GSI Helmholtzzentrum fuer Schwerionenforschung GmbH       #
#                                                                              #
#              This software is distributed under the terms of the             #
#              GNU Lesser General Public Licence (LGPL) version 3,             #
#                  copied verbatim in the file "LICENSE"                       #
################################################################################

include_guard(GLOBAL)

find_package(Git QUIET)

# fairmq_is_git_toplevel(<var> <dir>)
#
# Sets <var> to TRUE if <dir> is the top-level folder of a git work tree,
# else to FALSE. Asks git, so a linked work tree (git worktree) and a
# submodule also count. A folder inside the work tree of another repository
# does not count, for example a source tarball extracted into a git clone.
function(fairmq_is_git_toplevel var dir)
  set(${var} FALSE PARENT_SCOPE)
  if(NOT GIT_EXECUTABLE)
    return()
  endif()
  execute_process(COMMAND ${GIT_EXECUTABLE} rev-parse --show-toplevel
    OUTPUT_VARIABLE top
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
    RESULT_VARIABLE res
    WORKING_DIRECTORY ${dir}
  )
  if(NOT res EQUAL 0 OR top STREQUAL "")
    return()
  endif()
  file(REAL_PATH "${top}" top)
  file(REAL_PATH "${dir}" dir)
  if(top STREQUAL dir)
    set(${var} TRUE PARENT_SCOPE)
  endif()
endfunction()
