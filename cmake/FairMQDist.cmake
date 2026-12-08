################################################################################
# Copyright (C) 2026 GSI Helmholtzzentrum fuer Schwerionenforschung GmbH       #
#                                                                              #
#              This software is distributed under the terms of the             #
#              GNU Lesser General Public Licence (LGPL) version 3,             #
#                  copied verbatim in the file "LICENSE"                       #
################################################################################

# Make the source tarball FairMQ-<version>.tar.gz from a git checkout.
#
# include(FairMQDist) adds the target dist. It writes the tarball and its
# checksum file to the build directory. Only in a git checkout, and only if
# FairMQ is the top-level project.
#
# The target runs this file as a script. You can also run it directly:
#
#   cmake [-DREV=<rev>] [-DOUTDIR=<dir>] [-DALLOW_DIRTY=ON] -P cmake/FairMQDist.cmake
#
# REV          commit or tag to package (default: HEAD)
# OUTDIR       folder for the tarball (default: the current folder)
# ALLOW_DIRTY  package HEAD although the work tree has changes
#
# The tarball contains:
#
# - the files of the commit, without the git history,
# - the files of each git submodule at the commit that the superproject
#   records (also nested submodules),
# - cmake/FairMQDistInfo.cmake with the version and the date from git,
# - codemeta.json and .zenodo.json with the version.
#
# A build from the tarball needs no git. The tarball is reproducible: the same
# commit gives the same bytes.
#
# How: in a temporary bare repository that borrows the objects of the checkout
# and of its submodules (objects/info/alternates), one index gets the tree of
# the commit, the tree of each submodule in place of its gitlink, and the
# generated files. "git archive" then writes this tree. Thus git makes all of
# the tar file: entry order, modes (tar.umask), owner, mtime and gzip. The
# archive commands of CMake take the owner and the modes from the disk, so
# they cannot give the same bytes for each user.

include_guard(GLOBAL)

include(${CMAKE_CURRENT_LIST_DIR}/FairMQGit.cmake)

if(NOT CMAKE_SCRIPT_MODE_FILE)
  fairmq_is_git_toplevel(_fairmq_is_git ${PROJECT_SOURCE_DIR})
  if(PROJECT_IS_TOP_LEVEL AND _fairmq_is_git)
    add_custom_target(dist
      COMMAND ${CMAKE_COMMAND} -DOUTDIR=${PROJECT_BINARY_DIR}
              -P ${CMAKE_CURRENT_LIST_FILE}
      COMMENT "Making the source tarball"
      VERBATIM USES_TERMINAL
    )
  endif()
  return()
endif()

# Script mode
cmake_minimum_required(VERSION 3.25)

set(name FairMQ)
set(dist_info cmake/FairMQDistInfo.cmake)
get_filename_component(repo "${CMAKE_CURRENT_LIST_DIR}/.." REALPATH)
if(NOT REV)
  set(REV HEAD)
endif()
if(NOT OUTDIR)
  set(OUTDIR .)
endif()
get_filename_component(OUTDIR "${OUTDIR}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_BINARY_DIR}")

function(fail)
  string(JOIN "" msg ${ARGN})
  message(FATAL_ERROR "FairMQDist.cmake: ${msg}")
endfunction()

# git archive --mtime needs git 2.40
find_package(Git 2.40 QUIET)
if(NOT Git_FOUND)
  fail("Needs git 2.40 or later")
endif()

# git(<out> <dir> <args>...): run git in <dir>, stop on an error.
function(git out dir)
  execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${dir}" ${ARGN}
    OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr RESULT_VARIABLE res
    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_STRIP_TRAILING_WHITESPACE)
  if(NOT res EQUAL 0)
    string(JOIN " " cmd ${ARGN})
    fail("git ${cmd} failed in ${dir}:\n${stderr}")
  endif()
  set(${out} "${stdout}" PARENT_SCOPE)
endfunction()

# Collect each submodule (also nested) of <commit> in <dir> as
# <path>|<commit> in subs, and its object folder in objects.
function(collect_submodules dir commit prefix)
  git(tree "${dir}" ls-tree -r ${commit})
  string(REPLACE "\n" ";" tree "${tree}")
  foreach(entry IN LISTS tree)
    if(NOT entry MATCHES "^160000 commit ([0-9a-f]+)\t(.+)$")
      continue()
    endif()
    set(sha ${CMAKE_MATCH_1})
    set(path ${CMAKE_MATCH_2})
    set(sub "${dir}/${path}")
    fairmq_is_git_toplevel(ok "${sub}")
    if(NOT ok)
      fail("The submodule ${prefix}${path} is not checked out. "
           "Run: git submodule update --init --recursive")
    endif()
    execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${sub}" cat-file -e "${sha}^{commit}"
      RESULT_VARIABLE res OUTPUT_QUIET ERROR_QUIET)
    if(NOT res EQUAL 0)
      fail("The submodule ${prefix}${path} does not have the commit ${sha}. "
           "Run: git submodule update --init --recursive")
    endif()
    git(objects "${sub}" rev-parse --path-format=absolute --git-path objects)
    set_property(GLOBAL APPEND PROPERTY dist_subs "${prefix}${path}|${sha}")
    set_property(GLOBAL APPEND PROPERTY dist_objects "${objects}")
    collect_submodules("${sub}" ${sha} "${prefix}${path}/")
  endforeach()
endfunction()

# The commit and its version
git(commit "${repo}" rev-parse --verify "${REV}^{commit}")
if(NOT ALLOW_DIRTY AND REV STREQUAL "HEAD")
  git(status "${repo}" status --porcelain --untracked-files=no)
  if(NOT status STREQUAL "")
    fail("The work tree has changes. The tarball contains the commit only. "
         "Commit the changes, or use -DALLOW_DIRTY=ON.\n${status}")
  endif()
endif()
git(shallow "${repo}" rev-parse --is-shallow-repository)
if(shallow STREQUAL "true")
  fail("The clone is shallow. Run: git fetch --unshallow --tags")
endif()
execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${repo}" describe --tags --match "v*" ${commit}
  OUTPUT_VARIABLE version OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
  RESULT_VARIABLE res)
if(NOT res EQUAL 0)
  fail("No tag \"v*\" is reachable from ${REV}. Run: git fetch --tags")
endif()
string(REGEX REPLACE "^v" "" version "${version}")
git(date "${repo}" log -1 --format=%cd ${commit})
git(mtime "${repo}" log -1 --format=%ct ${commit})
set(prefix "${name}-${version}/")

# The temporary repository
git(objects "${repo}" rev-parse --path-format=absolute --git-path objects)
set_property(GLOBAL PROPERTY dist_subs)
set_property(GLOBAL PROPERTY dist_objects "${objects}")
collect_submodules("${repo}" ${commit} "")
get_property(subs GLOBAL PROPERTY dist_subs)
get_property(alternates GLOBAL PROPERTY dist_objects)

string(RANDOM LENGTH 8 tag)
set(tmp "${OUTDIR}/.dist-${tag}")
file(REMOVE_RECURSE "${tmp}")
file(MAKE_DIRECTORY "${OUTDIR}")
git(_ "${OUTDIR}" init --quiet --bare "${tmp}")
file(MAKE_DIRECTORY "${tmp}/empty")
string(JOIN "\n" alternates ${alternates})
file(WRITE "${tmp}/objects/info/alternates" "${alternates}\n")
# update-index needs a work tree. It stays empty.
set(tgit "${GIT_EXECUTABLE}" --git-dir "${tmp}" --work-tree "${tmp}/empty")

function(tgit out)
  execute_process(COMMAND ${tgit} ${ARGN}
    OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr RESULT_VARIABLE res
    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_STRIP_TRAILING_WHITESPACE)
  if(NOT res EQUAL 0)
    file(REMOVE_RECURSE "${tmp}")
    string(JOIN " " cmd ${ARGN})
    fail("git ${cmd} failed:\n${stderr}")
  endif()
  set(${out} "${stdout}" PARENT_SCOPE)
endfunction()

# Add a file with the given content to the index
function(add_file path content)
  file(WRITE "${tmp}/blob" "${content}")
  tgit(blob hash-object -w --no-filters "${tmp}/blob")
  tgit(_ update-index --add --cacheinfo "100644,${blob},${path}")
endfunction()

# The tree: the commit, each submodule in place of its gitlink, the generated
# files
tgit(_ read-tree ${commit})
foreach(sub IN LISTS subs)
  string(REPLACE "|" ";" sub "${sub}")
  list(GET sub 0 path)
  list(GET sub 1 sha)
  tgit(_ update-index --force-remove "${path}")
  tgit(_ read-tree "--prefix=${path}/" "${sha}^{tree}")
endforeach()

# add_versioned_json(FILE <file> KEY <key> AFTER <after>)
#
# Add <file> of the commit, with "<key>": "<version>". A new key goes on the
# line after the key <after>. The text of the file stays as it is: string(JSON)
# would sort the keys. The files in git have no version: only the tag gives it.
function(add_versioned_json)
  cmake_parse_arguments(PARSE_ARGV 0 arg "" "FILE;KEY;AFTER" "")
  execute_process(COMMAND ${tgit} cat-file blob "${commit}:${arg_FILE}"
    OUTPUT_VARIABLE content RESULT_VARIABLE res ERROR_QUIET)
  if(NOT res EQUAL 0)
    return()
  endif()
  set(entry "\"${arg_KEY}\": \"${version}\"")
  if(content MATCHES "\n +\"${arg_KEY}\": \"[^\"]*\"")
    string(REGEX REPLACE "(\n +)\"${arg_KEY}\": \"[^\"]*\"" "\\1${entry}"
           content "${content}")
  elseif(content MATCHES "\n +\"${arg_AFTER}\": [^\n]*,\n")
    string(REGEX REPLACE "(\n( +)\"${arg_AFTER}\": [^\n]*,\n)" "\\1\\2${entry},\n"
           content "${content}")
  else()
    fail("${arg_FILE}: cannot find \"${arg_AFTER}\" to add \"${arg_KEY}\"")
  endif()
  add_file(${arg_FILE} "${content}")
endfunction()

string(CONCAT dist_info_content
  "# Written by cmake/FairMQDist.cmake from git. "
  "cmake/FairMQVersion.cmake reads it.\n"
  "set(FAIRMQ_DIST_GIT_VERSION \"${version}\")\n"
  "set(FAIRMQ_DIST_GIT_DATE \"${date}\")\n"
  "set(FAIRMQ_DIST_GIT_COMMIT \"${commit}\")\n")
add_file(${dist_info} "${dist_info_content}")
add_versioned_json(FILE codemeta.json KEY softwareVersion AFTER developmentStatus)
add_versioned_json(FILE .zenodo.json KEY version AFTER title)
tgit(tree write-tree)

# The tarball
set(tarball "${OUTDIR}/${name}-${version}.tar.gz")
tgit(_ -c tar.umask=0022 -c "tar.tar.gz.command=git archive gzip" archive --format=tar.gz "--prefix=${prefix}"
     "--mtime=@${mtime}" -o "${tarball}" ${tree})
file(REMOVE_RECURSE "${tmp}")
file(SHA256 "${tarball}" sha256)
get_filename_component(base "${tarball}" NAME)
file(WRITE "${tarball}.sha256" "${sha256}  ${base}\n")
message("${tarball}\n  version ${version}\n  sha256  ${sha256}")
