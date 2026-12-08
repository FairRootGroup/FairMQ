#!/bin/bash

################################################################################
# Copyright (C) 2026 GSI Helmholtzzentrum fuer Schwerionenforschung GmbH       #
#                                                                              #
#              This software is distributed under the terms of the             #
#              GNU Lesser General Public Licence (LGPL) version 3,             #
#                  copied verbatim in the file "LICENSE"                       #
################################################################################

# Checks a source tarball made by cmake/FairMQDist.cmake:
#   1. extract it to a temporary folder, outside of any git repository
#   2. configure, build, test and install it with a git that always fails
#   3. check the version in Version.h and in the installed CMake package
#
# Usage: check-dist.sh <FairMQ-<version>.tar.gz> [extra cmake configure args...]
#
# Dependencies of FairMQ must be found via the environment variable
# CMAKE_PREFIX_PATH or extra cmake args.

set -euo pipefail

if [ $# -lt 1 ]; then
  echo "Usage: $0 <FairMQ-<version>.tar.gz> [extra cmake configure args...]" >&2
  exit 2
fi

here=$(cd "$(dirname "$0")" && pwd)
tarball=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
shift

name=$(basename "$tarball" .tar.gz)
git_version=${name#FairMQ-}
version=$(echo "$git_version" | grep -oE '^[0-9]+(\.[0-9]+)*')

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

echo "--- extract $tarball"
tar -xzf "$tarball" -C "$work"
src="$work/$name"
if [ -e "$src/.git" ]; then
  echo "ERROR: the tarball contains .git" >&2
  exit 1
fi

# A git that always fails: the build must not need it
mkdir "$work/bin"
printf '#!/bin/sh\necho "git is not available in check-dist.sh" >&2\nexit 1\n' > "$work/bin/git"
chmod +x "$work/bin/git"
export PATH="$work/bin:$PATH"

echo "--- configure, build and test"
cmake -S "$src" -B "$work/build" -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_INSTALL_PREFIX="$work/install" \
  -DBUILD_TESTING=ON \
  "$@" | tee "$work/configure.log"
grep -q "(version from .*FairMQDistInfo.cmake)" "$work/configure.log"
cmake --build "$work/build"
ctest --test-dir "$work/build" --output-on-failure --no-tests=error --parallel "$(nproc)"

echo "--- check the version $version ($git_version)"
header="$work/build/fairmq/Version.h"
grep -q "^#define FAIRMQ_VERSION \"$version\"$" "$header"
grep -q "^#define FAIRMQ_GIT_VERSION \"$git_version\"$" "$header"

echo "--- install and check the installed package"
# check-install.sh of the tarball, so the check matches the tarball
"$src/test/consumer/check-install.sh" "$work/build" \
  -DEXPECTED_FAIRMQ_GIT_VERSION="$git_version" "$@"

echo "--- $name: OK"
