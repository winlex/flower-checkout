#!/usr/bin/env bash
# Check A: two sequential imports create exactly one order and keep its status.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$SCRIPT_DIR/lib.sh"
require_check_dependencies

"$CHECK_ROOT_DIR/manual-tests/reset-db.sh" >/dev/null
PAYLOAD="$(cat "$ORDER_FILE")"

echo "==> Check A: idempotent import"

api_request POST /api/import "$PAYLOAD"
assert_status 201 "first import"
assert_json '.created | length == 1' "first import created"
assert_json '.existing | length == 0' "first import existing"
ORDER_ID="$(json_get '.created[0]')"
assert_json '(.orders | length) == 1 and .orders[0].externalId == $id and .orders[0].status == "NEW"' "first import order" --arg id "$ORDER_ID"
echo "First import (HTTP $RESPONSE_CODE):"
print_json

api_request POST /api/import "$PAYLOAD"
assert_status 200 "second import"
assert_json '(.created | length) == 0 and .existing == [$id]' "second import existing" --arg id "$ORDER_ID"
assert_json '.orders[0].externalId == $id and .orders[0].status == "NEW"' "second import keeps status" --arg id "$ORDER_ID"
echo "Second import (HTTP $RESPONSE_CODE):"
print_json

api_request GET /api/orders
assert_status 200 "orders list"
assert_json '(.orders | length) == 1' "only one order in the database"
assert_json '[.orders[] | select(.externalId == $id)] | length == 1' "exactly one order" --arg id "$ORDER_ID"
assert_json '[.orders[] | select(.externalId == $id)][0].status == "NEW"' "status is unchanged" --arg id "$ORDER_ID"
echo "Orders list (HTTP $RESPONSE_CODE):"
print_json

echo "PASS: check A"
