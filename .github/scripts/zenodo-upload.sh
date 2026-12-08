#!/usr/bin/env bash
# Copyright (C) 2026 GSI Helmholtzzentrum fuer Schwerionenforschung GmbH
#
# SPDX-License-Identifier: LGPL-3.0-only

# Publish a FairMQ release on Zenodo as a new version of a concept record.
#
# Usage: zenodo-upload.sh [--api <url>] --concept <id> --zenodo-json <file>
#                         --version <version> --tag <tag> --date <YYYY-MM-DD>
#                         [--no-publish] <file>...
#
# Uses the deposit API of Zenodo (https://developers.zenodo.org/):
#
# 1. find the latest published version of the concept record
#    (GET /deposit/depositions?q=conceptrecid:<id>)
# 2. make a new version (POST /deposit/depositions/<id>/actions/newversion)
# 3. remove the files that the new version copied from the old version
# 4. upload the files to the bucket of the new version
# 5. set the metadata: the metadata of the previous version (for example the
#    grants and the communities), with the fields of the .zenodo.json of the
#    tarball, the version, the date and the tag on top
# 6. publish (POST .../actions/publish), unless --no-publish
#
# If a step fails before the publication, the script discards the new version.
# The token comes from the environment variable ZENODO_TOKEN. It needs the
# scopes deposit:write and deposit:actions. Needs bash, curl and jq.

set -euo pipefail

repo_url=https://github.com/FairRootGroup/FairMQ
api=https://zenodo.org/api
publish=true
concept= zenodo_json= version= tag= date=

while [ $# -gt 0 ]; do
  case $1 in
    --api) api=${2%/}; shift 2 ;;
    --concept) concept=$2; shift 2 ;;
    --zenodo-json) zenodo_json=$2; shift 2 ;;
    --version) version=$2; shift 2 ;;
    --tag) tag=$2; shift 2 ;;
    --date) date=$2; shift 2 ;;
    --no-publish) publish=false; shift ;;
    --) shift; break ;;
    -*) echo "error: unknown option $1" >&2; exit 2 ;;
    *) break ;;
  esac
done
for v in concept zenodo_json version tag date; do
  if [ -z "${!v}" ]; then echo "error: --${v//_/-} is missing" >&2; exit 2; fi
done
if [ $# -eq 0 ]; then echo "error: no files to upload" >&2; exit 2; fi
if [ -z "${ZENODO_TOKEN:-}" ]; then echo "error: set ZENODO_TOKEN" >&2; exit 2; fi

# zenodo <method> <url or path> [curl args...]: print the response body. On
# an HTTP error, print the body to stderr and fail.
zenodo() {
  local method=$1 url=$2 body
  shift 2
  case $url in http*) ;; *) url=$api$url ;; esac
  if ! body=$(curl --silent --show-error --fail-with-body -X "$method" \
                -H "Authorization: Bearer $ZENODO_TOKEN" \
                -H "User-Agent: FairMQ-release/1.0 (+$repo_url)" \
                -H "Accept: application/json" "$@" "$url"); then
    echo "error: $method $url: ${body:0:2000}" >&2
    return 1
  fi
  printf '%s\n' "$body"
}

# The metadata of .zenodo.json. The new version keeps the other metadata of
# the previous version, for example the grants and the communities.
new_meta=$(jq --arg version "$version" --arg date "$date" \
          --arg tree "$repo_url/tree/$tag" '
  .upload_type //= "software"
  | .version = $version
  | .publication_date = $date
  | .related_identifiers += [{identifier: $tree, relation: "isSupplementTo",
                              resource_type: "software", scheme: "url"}]
  ' "$zenodo_json")

# All versions of the concept, newest first. The list can also contain
# unpublished drafts (for example of a failed GitHub integration run):
# newversion needs a published version.
versions=$(zenodo GET /deposit/depositions --get \
             --data-urlencode "q=conceptrecid:$concept" \
             --data-urlencode sort=mostrecent \
             --data-urlencode all_versions=true \
             --data-urlencode size=100 |
           jq -c --arg c "$concept" \
             'map(select((.conceptrecid | tostring) == $c))')
jq -r '.[] | select(.submitted != true)
       | "warning: unpublished draft \(.id), version \(.metadata.version // "-")"' \
  <<<"$versions" >&2
latest=$(jq -c 'map(select(.submitted == true)) | first // empty' <<<"$versions")
if [ -z "$latest" ]; then
  echo "error: no published record with the concept id $concept belongs to" \
       "the owner of the token" >&2
  exit 1
fi
latest_id=$(jq -r .id <<<"$latest")
latest_version=$(jq -r '.metadata.version // ""' <<<"$latest")
echo "latest version: record $latest_id, version $latest_version"
# The GitHub integration saved the tag name, for example v1.12.0
if [ "${latest_version#v}" = "$version" ]; then
  echo "error: the latest version is already $version" >&2
  exit 1
fi
# Zenodo shows the version added last as the newest one
if [ -n "$latest_version" ] && [ "$(printf '%s\n' "$version" "${latest_version#v}" |
                                    sort -V | head -n 1)" = "$version" ]; then
  echo "error: $version is older than the latest version $latest_version" >&2
  exit 1
fi

draft_url=$(zenodo POST "/deposit/depositions/$latest_id/actions/newversion" |
            jq -r .links.latest_draft)
draft=$(zenodo GET "$draft_url")
meta=$(jq -c --argjson new "$new_meta" '{metadata: ((.metadata // {}) + $new)}' \
         <<<"$draft")
draft_id=$(jq -r .id <<<"$draft")
echo "new version: draft $draft_id"

discard() {
  echo "error: discarding the draft $draft_id" >&2
  zenodo POST "/deposit/depositions/$draft_id/actions/discard" > /dev/null ||
    echo "error: the discard failed too" >&2
}
trap discard ERR

for id in $(jq -r '.files[]?.id' <<<"$draft"); do
  zenodo DELETE "/deposit/depositions/$draft_id/files/$id" > /dev/null
done
bucket=$(jq -r .links.bucket <<<"$draft")
for file in "$@"; do
  name=$(basename "$file")
  zenodo PUT "$bucket/$(jq -rn --arg n "$name" '$n | @uri')" \
    -H "Content-Type: application/octet-stream" --data-binary "@$file" > /dev/null
  echo "uploaded: $name"
done
draft=$(zenodo PUT "/deposit/depositions/$draft_id" \
          -H "Content-Type: application/json" --data-binary "$meta")
if [ "$publish" = false ]; then
  echo "not published (--no-publish): $(jq -r .links.html <<<"$draft")"
  exit 0
fi
result=$(zenodo POST "/deposit/depositions/$draft_id/actions/publish")
trap - ERR
echo "published: $(jq -r '.doi + " " + .links.html' <<<"$result")"
