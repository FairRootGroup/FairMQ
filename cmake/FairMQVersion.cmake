################################################################################
# Copyright (C) 2018-2026 GSI Helmholtzzentrum fuer Schwerionenforschung GmbH  #
#                                                                              #
#              This software is distributed under the terms of the             #
#              GNU Lesser General Public Licence (LGPL) version 3,             #
#                  copied verbatim in the file "LICENSE"                       #
################################################################################

include_guard(GLOBAL)

include(FairMQGit)

# fairmq_get_version()
#
# Call before project(). Sets these variables in the scope of the caller:
#
#   PROJECT_VERSION      1.12.0
#   PROJECT_GIT_VERSION  1.12.0-4-g1a2b3c4
#   PROJECT_DATE         the commit date, same as PROJECT_GIT_DATE
#   PROJECT_GIT_DATE     the commit date (git log -1 --format=%cd)
#
# The function uses the first of these sources that gives a version:
#
#   1. cmake/FairMQDistInfo.cmake. Only a source tarball made by
#      cmake/FairMQDist.cmake has this file.
#   2. git describe --tags --dirty --match "v*", if git reports the source
#      folder as the top-level folder of a work tree (fairmq_is_git_toplevel).
#   3. The cache variables FAIRMQ_GIT_VERSION and FAIRMQ_GIT_DATE, for
#      example -DFAIRMQ_GIT_VERSION=1.12.0 on the command line. For
#      compatibility, a top-level build also reads PROJECT_GIT_VERSION and
#      PROJECT_GIT_DATE from the cache.
#   4. Version 0.0.0.0, with a warning.
function(fairmq_get_version)
  cmake_path(GET CMAKE_CURRENT_FUNCTION_LIST_DIR PARENT_PATH src)
  set(version)
  set(date)
  set(git_date)

  set(dist_info ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/FairMQDistInfo.cmake)
  if(EXISTS ${dist_info})
    include(${dist_info})
    set(version ${FAIRMQ_DIST_GIT_VERSION})
    set(date ${FAIRMQ_DIST_GIT_DATE})
    set(origin "${dist_info}")
  endif()

  set(is_git FALSE)
  if(NOT version)
    fairmq_is_git_toplevel(is_git ${src})
  endif()
  if(NOT version AND is_git)
    execute_process(COMMAND ${GIT_EXECUTABLE} describe --tags --dirty --match "v*"
      OUTPUT_VARIABLE version
      OUTPUT_STRIP_TRAILING_WHITESPACE
      ERROR_QUIET
      RESULT_VARIABLE res
      WORKING_DIRECTORY ${src}
    )
    if(res EQUAL 0 AND version MATCHES "^v")
      string(SUBSTRING ${version} 1 -1 version)
      set(origin "git describe")
    else()
      set(version)
    endif()
    # The date does not need the tags
    execute_process(COMMAND ${GIT_EXECUTABLE} log -1 --format=%cd
      OUTPUT_VARIABLE git_date
      OUTPUT_STRIP_TRAILING_WHITESPACE
      ERROR_QUIET
      WORKING_DIRECTORY ${src}
    )
  endif()

  if(NOT version AND FAIRMQ_GIT_VERSION)
    set(version ${FAIRMQ_GIT_VERSION})
    set(date ${FAIRMQ_GIT_DATE})
    set(origin "FAIRMQ_GIT_VERSION")
  endif()
  # Compatibility: before, a top-level build accepted -DPROJECT_GIT_VERSION.
  # Read only the cache: a parent project can set PROJECT_GIT_VERSION for itself.
  if(NOT version AND NOT "$CACHE{PROJECT_GIT_VERSION}" STREQUAL ""
     AND CMAKE_SOURCE_DIR STREQUAL src)
    set(version $CACHE{PROJECT_GIT_VERSION})
    set(date $CACHE{PROJECT_GIT_DATE})
    set(origin "PROJECT_GIT_VERSION")
  endif()
  if(NOT date)
    set(date "${git_date}")
  endif()

  if(NOT version)
    set(version 0.0.0.0)
    set(origin "fallback")
    message(WARNING "FairMQ cannot find its version and uses 0.0.0.0. "
      "find_package(FairMQ <version>) does not accept this version. Do one of these:\n"
      "  - Build from the release tarball FairMQ-<version>.tar.gz of a GitHub release.\n"
      "  - Build from a git clone that has the tags (no shallow clone).\n"
      "  - Give the version: -DFAIRMQ_GIT_VERSION=<version>")
  endif()
  if(NOT date)
    set(date "Thu Jan 1 00:00:00 1970 +0000")
  endif()

  if(NOT version MATCHES "^[0-9]+(\\.[0-9]+)*")
    message(FATAL_ERROR "The FairMQ version '${version}' (from ${origin}) "
      "does not start with a version number.")
  endif()
  set(PROJECT_VERSION ${CMAKE_MATCH_0} PARENT_SCOPE)
  set(PROJECT_GIT_VERSION ${version} PARENT_SCOPE)
  set(PROJECT_DATE ${date} PARENT_SCOPE)
  set(PROJECT_GIT_DATE ${date} PARENT_SCOPE)
  set(PROJECT_VERSION_ORIGIN ${origin} PARENT_SCOPE)
endfunction()
