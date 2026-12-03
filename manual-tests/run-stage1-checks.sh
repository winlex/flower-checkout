#!/usr/bin/env bash
# Runs the full stage 1 verification: shell checks A/B/C and PHPUnit tests.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$SCRIPT_DIR/lib.sh"
require_check_dependencies

SERVER_PID=""
SERVER_LOG="$CHECK_ROOT_DIR/server/var/log/test-server.log"

cleanup() {
    if [[ -n "$SERVER_PID" ]]; then
        # php -S with PHP_CLI_SERVER_WORKERS forks workers; kill the whole group.
        kill -TERM -- "-$SERVER_PID" 2>/dev/null \
            || pkill -TERM -P "$SERVER_PID" 2>/dev/null \
            || true
        kill "$SERVER_PID" 2>/dev/null || true
        wait "$SERVER_PID" 2>/dev/null || true
    fi
}
trap cleanup EXIT

"$CHECK_ROOT_DIR/manual-tests/reset-db.sh"

if curl -fsS "$BASE_URL/api/orders" >/dev/null 2>&1; then
    echo "==> Using the server already running at $BASE_URL"
else
    echo "==> Starting the native PHP server at $BASE_URL (4 workers)"
    mkdir -p "$(dirname "$SERVER_LOG")"
    (
        cd "$CHECK_ROOT_DIR/server"
        exec setsid env PHP_CLI_SERVER_WORKERS=4 php -S 127.0.0.1:8080 -t public public/index.php
    ) >"$SERVER_LOG" 2>&1 &
    SERVER_PID=$!

    READY=0
    for _ in $(seq 1 100); do
        if curl -fsS "$BASE_URL/api/orders" >/dev/null 2>&1; then
            READY=1
            break
        fi
        sleep 0.2
    done

    if [[ "$READY" -ne 1 ]]; then
        echo "FAIL: server did not start; log:" >&2
        cat "$SERVER_LOG" >&2 || true
        exit 1
    fi
fi

"$CHECK_ROOT_DIR/manual-tests/test-idempotent-import.sh"
"$CHECK_ROOT_DIR/manual-tests/test-concurrent-import.sh"
"$CHECK_ROOT_DIR/manual-tests/test-release.sh"

echo "==> Running PHPUnit integration tests"
(
    cd "$CHECK_ROOT_DIR/server"
    BASE_URL="$BASE_URL" vendor/bin/phpunit "$@"
)

echo "==> Resetting the database to a clean state"
"$CHECK_ROOT_DIR/manual-tests/reset-db.sh" >/dev/null

echo "PASS: stage 1 checks"
