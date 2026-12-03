#!/usr/bin/env bash
# Check C: release is idempotent and a later import does not reset the status.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$SCRIPT_DIR/lib.sh"
require_check_dependencies

"$CHECK_ROOT_DIR/manual-tests/reset-db.sh" >/dev/null
PAYLOAD="$(cat "$ORDER_FILE")"

echo "==> Check C: idempotent release"

api_request POST /api/import "$PAYLOAD"
assert_status 201 "import"
ORDER_ID="$(json_get '.created[0]')"
assert_json '.orders[0].status == "NEW"' "imported order status"

api_request POST "/api/orders/$ORDER_ID/release"
assert_status 200 "first release"
assert_json '.result == "released"' "first release result"
assert_json '.alreadyReleased == false' "first release flag"
assert_json '.order.status == "RELEASED"' "first release status"
echo "First release (HTTP $RESPONSE_CODE):"
print_json

api_request POST "/api/orders/$ORDER_ID/release"
assert_status 200 "second release"
assert_json '.result == "released"' "second release result"
assert_json '.alreadyReleased == true' "second release flag"
assert_json '.order.status == "RELEASED"' "second release status"
echo "Second release (HTTP $RESPONSE_CODE):"
print_json

api_request POST /api/import "$PAYLOAD"
assert_status 200 "import after release"
assert_json '(.created | length) == 0 and .existing == [$id]' "import after release existing" --arg id "$ORDER_ID"
assert_json '.orders[0].status == "RELEASED"' "import does not reset status"
echo "Import after release (HTTP $RESPONSE_CODE):"
print_json

api_request GET "/api/orders/$ORDER_ID"
assert_status 200 "get order"
assert_json '.order.status == "RELEASED"' "persisted status"
echo "Get order (HTTP $RESPONSE_CODE):"
print_json

api_request POST /api/orders/UNKNOWN-ORDER/release
assert_status 404 "unknown order release"
assert_json '.error != null' "unknown order error"

echo "PASS: check C"
