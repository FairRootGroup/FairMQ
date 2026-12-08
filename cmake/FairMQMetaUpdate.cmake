################################################################################
# Copyright (C) 2026 GSI Helmholtzzentrum fuer Schwerionenforschung GmbH       #
#                                                                              #
#              This software is distributed under the terms of the             #
#              GNU Lesser General Public Licence (LGPL) version 3,             #
#                  copied verbatim in the file "LICENSE"                       #
################################################################################

# Copy the people in AUTHORS and CONTRIBUTORS into codemeta.json and
# .zenodo.json:
#
#   cmake -P cmake/FairMQMetaUpdate.cmake
#
# AUTHORS and CONTRIBUTORS are the source: the script writes the lists in the
# JSON files again from them. The other text of the JSON files stays as it is.
#
# A line of AUTHORS or CONTRIBUTORS:
#
#   <family name>, <given name> [<<email>>] [[https://orcid.org/<orcid>]]

cmake_minimum_required(VERSION 3.25)

get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/.." REALPATH)

function(fail)
  string(JOIN "" msg ${ARGN})
  message(FATAL_ERROR "FairMQMetaUpdate.cmake: ${msg}")
endfunction()

function(json_string out value)
  string(REPLACE "\\" "\\\\" value "${value}")
  string(REPLACE "\"" "\\\"" value "${value}")
  set(${out} "\"${value}\"" PARENT_SCOPE)
endfunction()

# Read the people of <file> as a list of entries
# <family>|<given>|<email>|<orcid url>.
function(read_people out file)
  file(STRINGS "${root}/${file}" lines ENCODING UTF-8)
  set(people)
  foreach(line IN LISTS lines)
    string(STRIP "${line}" line)
    set(re "^([^,<[]*[^ ,<[]), *([^,<[]*[^ ,<[]) *(<([^ <>]+@[^ <>]+)>)? *(\\[([^] ]+)\\])?$")
    if(NOT line MATCHES "${re}")
      fail("Cannot read the line \"${line}\" of ${file}")
    endif()
    list(APPEND people "${CMAKE_MATCH_1}|${CMAKE_MATCH_2}|${CMAKE_MATCH_4}|${CMAKE_MATCH_6}")
  endforeach()
  set(${out} "${people}" PARENT_SCOPE)
endfunction()

# render(<out> STYLE <codemeta|zenodo> INDENT <unit> [TYPE <type>]
#        PEOPLE <person>...)
#
# Render the people as a JSON array, indented by <unit> per level. TYPE sets
# the "type" of each entry in the zenodo style.
function(render out)
  cmake_parse_arguments(PARSE_ARGV 1 arg "" "STYLE;INDENT;TYPE" "PEOPLE")
  set(style "${arg_STYLE}")
  set(type "${arg_TYPE}")
  set(unit "${arg_INDENT}")
  set(i2 "${unit}${unit}")
  set(i3 "${unit}${unit}${unit}")
  set(entries)
  foreach(person IN LISTS arg_PEOPLE)
    string(REPLACE "|" ";" person "${person}")
    list(GET person 0 family)
    list(GET person 1 given)
    list(GET person 2 email)
    list(GET person 3 orcid)
    set(fields)
    if(style STREQUAL "codemeta")
      list(APPEND fields "\"@type\": \"Person\"")
      if(orcid)
        json_string(v "${orcid}")
        list(APPEND fields "\"@id\": ${v}")
      endif()
      json_string(v "${given}")
      list(APPEND fields "\"givenName\": ${v}")
      json_string(v "${family}")
      list(APPEND fields "\"familyName\": ${v}")
      if(email)
        json_string(v "${email}")
        list(APPEND fields "\"email\": ${v}")
      endif()
    else()
      if(type)
        list(APPEND fields "\"type\": \"${type}\"")
      endif()
      if(orcid MATCHES "^https://orcid\\.org/(.+)$")
        json_string(v "${CMAKE_MATCH_1}")
        list(APPEND fields "\"orcid\": ${v}")
      endif()
      json_string(v "${family}, ${given}")
      list(APPEND fields "\"name\": ${v}")
    endif()
    list(JOIN fields ",\n${i3}" fields)
    list(APPEND entries "${i2}{\n${i3}${fields}\n${i2}}")
  endforeach()
  if(entries)
    list(JOIN entries ",\n" entries)
    set(${out} "[\n${entries}\n${unit}]" PARENT_SCOPE)
  else()
    set(${out} "[]" PARENT_SCOPE)
  endif()
endfunction()

# Replace the array of the top-level key <key> in <content>.
function(replace_array out content key array)
  if(NOT content MATCHES "\n( +)\"${key}\": \\[")
    fail("Cannot find the key \"${key}\"")
  endif()
  set(indent "${CMAKE_MATCH_1}")
  set(head "\n${indent}\"${key}\": ")
  string(FIND "${content}" "${head}" begin)
  string(LENGTH "${head}" len)
  math(EXPR begin "${begin} + ${len}")
  string(SUBSTRING "${content}" ${begin} -1 rest)
  if(rest MATCHES "^\\[\\]")
    set(end 2)
  else()
    string(FIND "${rest}" "\n${indent}]" end)
    if(end EQUAL -1)
      fail("Cannot find the end of \"${key}\"")
    endif()
    string(LENGTH "\n${indent}]" len)
    math(EXPR end "${end} + ${len}")
  endif()
  string(SUBSTRING "${content}" 0 ${begin} before)
  string(SUBSTRING "${rest}" ${end} -1 after)
  set(${out} "${before}${array}${after}" PARENT_SCOPE)
endfunction()

# update(FILE <file> STYLE <codemeta|zenodo> AUTHORS <key>
#        CONTRIBUTORS <key> [CONTRIBUTOR_TYPE <type>])
#
# Write the arrays <key> of AUTHORS and CONTRIBUTORS in <file> again.
function(update)
  cmake_parse_arguments(PARSE_ARGV 0 arg ""
    "FILE;STYLE;AUTHORS;CONTRIBUTORS;CONTRIBUTOR_TYPE" "")
  set(file "${root}/${arg_FILE}")
  if(NOT EXISTS "${file}")
    message(STATUS "Skipping ${arg_FILE}: no such file")
    return()
  endif()
  file(READ "${file}" content)
  string(JSON _ ERROR_VARIABLE err TYPE "${content}")
  if(err)
    fail("${arg_FILE}: ${err}")
  endif()
  # The indentation of one level is the indentation of the first key
  if(NOT content MATCHES "^{\n( +)\"")
    fail("${arg_FILE}: unknown format")
  endif()
  set(unit "${CMAKE_MATCH_1}")
  render(array STYLE ${arg_STYLE} INDENT "${unit}" PEOPLE ${authors})
  replace_array(content "${content}" ${arg_AUTHORS} "${array}")
  render(array STYLE ${arg_STYLE} INDENT "${unit}" TYPE "${arg_CONTRIBUTOR_TYPE}"
         PEOPLE ${contributors})
  replace_array(content "${content}" ${arg_CONTRIBUTORS} "${array}")
  string(JSON _ ERROR_VARIABLE err TYPE "${content}")
  if(err)
    fail("${arg_FILE}: the result is not valid JSON: ${err}")
  endif()
  file(WRITE "${file}" "${content}")
endfunction()

read_people(authors AUTHORS)
read_people(contributors CONTRIBUTORS)

update(FILE codemeta.json STYLE codemeta
       AUTHORS author CONTRIBUTORS contributor)
update(FILE .zenodo.json STYLE zenodo
       AUTHORS creators CONTRIBUTORS contributors CONTRIBUTOR_TYPE Other)
