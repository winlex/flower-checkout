#!/usr/bin/env bash
# Check B: two simultaneous imports produce exactly one order.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$SCRIPT_DIR/lib.sh"
require_check_dependencies

"$CHECK_ROOT_DIR/manual-tests/reset-db.sh" >/dev/null
PAYLOAD="$(cat "$ORDER_FILE")"

echo "==> Check B: concurrent import"

BODY_1="$(mktemp)"
BODY_2="$(mktemp)"
CODE_1="$(mktemp)"
CODE_2="$(mktemp)"
trap 'rm -f "$BODY_1" "$BODY_2" "$CODE_1" "$CODE_2"' EXIT

curl -sS -o "$BODY_1" -w '%{http_code}' \
    -X POST \
    -H 'Content-Type: application/json' \
    -H 'Accept: application/json' \
    --data-binary "$PAYLOAD" \
    "$BASE_URL/api/import" >"$CODE_1" &
PID_1=$!

curl -sS -o "$BODY_2" -w '%{http_code}' \
    -X POST \
    -H 'Content-Type: application/json' \
    -H 'Accept: application/json' \
    --data-binary "$PAYLOAD" \
    "$BASE_URL/api/import" >"$CODE_2" &
PID_2=$!

wait "$PID_1" "$PID_2"

STATUS_1="$(cat "$CODE_1")"
STATUS_2="$(cat "$CODE_2")"
RESPONSE_1="$(cat "$BODY_1")"
RESPONSE_2="$(cat "$BODY_2")"

echo "Request 1 (HTTP $STATUS_1):"
jq . <<<"$RESPONSE_1"
echo "Request 2 (HTTP $STATUS_2):"
jq . <<<"$RESPONSE_2"

if [[ "$STATUS_1 $STATUS_2" != "200 201" && "$STATUS_1 $STATUS_2" != "201 200" ]]; then
    echo "FAIL: expected one 201 and one 200, got $STATUS_1 and $STATUS_2" >&2
    exit 1
fi

ORDER_ID="$(jq -r '.created[0] // empty' <<<"$RESPONSE_1")"
if [[ -z "$ORDER_ID" ]]; then
    ORDER_ID="$(jq -r '.created[0] // empty' <<<"$RESPONSE_2")"
fi
if [[ -z "$ORDER_ID" ]]; then
    echo "FAIL: neither response reported a created order" >&2
    exit 1
fi

CREATED_RESPONSES=0
EXISTING_RESPONSES=0
for RESPONSE in "$RESPONSE_1" "$RESPONSE_2"; do
    if jq -e --arg id "$ORDER_ID" '.created == [$id]' >/dev/null 2>&1 <<<"$RESPONSE"; then
        CREATED_RESPONSES=$((CREATED_RESPONSES + 1))
    fi
    if jq -e --arg id "$ORDER_ID" '.existing == [$id]' >/dev/null 2>&1 <<<"$RESPONSE"; then
        EXISTING_RESPONSES=$((EXISTING_RESPONSES + 1))
    fi
done

if [[ "$CREATED_RESPONSES" -ne 1 || "$EXISTING_RESPONSES" -ne 1 ]]; then
    echo "FAIL: expected exactly one created and one existing response for $ORDER_ID" >&2
    exit 1
fi

api_request GET /api/orders
assert_status 200 "orders list"
assert_json '(.orders | length) == 1' "only one order in the database"
assert_json '[.orders[] | select(.externalId == $id)] | length == 1' "exactly one order" --arg id "$ORDER_ID"
assert_json '[.orders[] | select(.externalId == $id)][0].status == "NEW"' "new order status" --arg id "$ORDER_ID"

echo "Final orders list (HTTP $RESPONSE_CODE):"
print_json
echo "PASS: check B (order $ORDER_ID)"
