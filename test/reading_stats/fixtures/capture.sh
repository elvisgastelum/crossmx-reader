#!/usr/bin/env bash
# Saves sanitized stats responses from a sync server, for comparison with the
# fixtures. Owner only: agents never run this against a real server.
#
# Usage: SYNC_URL=https://host SYNC_USER=name SYNC_PASSWORD=secret \
#          test/reading_stats/fixtures/capture.sh <output-dir>
# Needs curl, jq and md5 (macOS) or md5sum.
set -euo pipefail

out=${1:?usage: capture.sh <output-dir>}
: "${SYNC_URL:?set SYNC_URL}" "${SYNC_USER:?set SYNC_USER}" "${SYNC_PASSWORD:?set SYNC_PASSWORD}"
mkdir -p "$out"

if command -v md5sum >/dev/null; then
  key=$(printf '%s' "$SYNC_PASSWORD" | md5sum | cut -d' ' -f1)
else
  key=$(printf '%s' "$SYNC_PASSWORD" | md5 -q)
fi

# Placeholders for anything that identifies the account, a device or a book.
sanitize='
  walk(if type == "object" then
    (if has("device_id") then .device_id = "DEVICE_ID" else . end)
    | (if has("title") then .title = "BOOK_TITLE" else . end)
    | (if has("document") then .document = "DOCUMENT_HASH" else . end)
    | (if has("device") then .device = "DEVICE_NAME" else . end)
    | (if has("username") then .username = "USERNAME" else . end)
  else . end)
  | walk(if type == "string" then gsub("[0-9a-f]{32}"; "DOCUMENT_HASH") | split($user) | join("USERNAME") else . end)'

capture() {
  local name=$1 path=$2 status body
  body=$(mktemp)
  # Headers go to the request only; the saved file holds the status and the body.
  status=$(curl -sS -o "$body" -w '%{http_code}' \
    -H "x-auth-user: $SYNC_USER" -H "x-auth-key: $key" -H 'Content-Type: application/json' \
    "$SYNC_URL$path")
  if jq -e . "$body" >/dev/null 2>&1; then
    jq --arg user "$SYNC_USER" "$sanitize" "$body" > "$out/$name.json"
  else
    printf '(non-JSON body, %s bytes)\n' "$(wc -c < "$body" | tr -d ' ')" > "$out/$name.json"
  fi
  printf '%s\n' "$status" > "$out/$name.status"
  rm -f "$body"
  echo "$name: HTTP $status"
}

capture summary /api/v1/stats/summary
capture overview '/api/v1/stats/overview?tz=0&days=7'
capture activity '/api/v1/stats/activity?tz=0'
