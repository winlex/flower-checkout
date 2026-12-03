#!/usr/bin/env bash
# Shared helpers for the live HTTP checks.
# shellcheck shell=bash

set -euo pipefail

CHECK_ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BASE_URL="${BASE_URL:-http://127.0.0.1:8080}"
BASE_URL="${BASE_URL%/}"
ORDER_FILE="${ORDER_FILE:-$CHECK_ROOT_DIR/marketplace-order.json}"

RESPONSE_BODY=""
RESPONSE_CODE=""

require_command() {
    if ! command -v "$1" >/dev/null 2>&1; then
        echo "Missing required command: $1" >&2
        exit 1
    fi
}

require_check_dependencies() {
    require_command curl
    require_command jq
    if [[ ! -f "$ORDER_FILE" ]]; then
        echo "Order file not found: $ORDER_FILE" >&2
        exit 1
    fi
}

# api_request METHOD PATH [BODY]
api_request() {
    local method="$1"
    local path="$2"
    local body="${3-}"
    local response_file

    response_file="$(mktemp)"
    if [[ -n "$body" ]]; then
        RESPONSE_CODE="$(curl -sS -o "$response_file" -w '%{http_code}' \
            -X "$method" \
            -H 'Content-Type: application/json' \
            -H 'Accept: application/json' \
            --data-binary "$body" \
            "$BASE_URL$path")"
    else
        RESPONSE_CODE="$(curl -sS -o "$response_file" -w '%{http_code}' \
            -X "$method" \
            -H 'Accept: application/json' \
            "$BASE_URL$path")"
    fi

    RESPONSE_BODY="$(cat "$response_file")"
    rm -f "$response_file"
}

assert_status() {
    local expected="$1"
    local context="${2:-request}"

    if [[ "$RESPONSE_CODE" != "$expected" ]]; then
        echo "FAIL: $context: expected HTTP $expected, got $RESPONSE_CODE" >&2
        echo "$RESPONSE_BODY" >&2
        exit 1
    fi
}

# assert_json FILTER CONTEXT [extra jq args...]
assert_json() {
    local filter="$1"
    local context="${2:-response}"
    shift 2

    if ! jq -e "$@" "$filter" >/dev/null 2>&1 <<<"$RESPONSE_BODY"; then
        echo "FAIL: $context: JSON assertion failed: $filter" >&2
        echo "$RESPONSE_BODY" >&2
        exit 1
    fi
}

# json_get FILTER [extra jq args...]
json_get() {
    local filter="$1"
    shift

    jq -r "$@" "$filter" <<<"$RESPONSE_BODY"
}

print_json() {
    jq . <<<"$RESPONSE_BODY"
}
