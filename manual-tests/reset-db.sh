#!/usr/bin/env bash
# Recreates the application schema from scratch and applies all migrations.
#
# Native:  ./manual-tests/reset-db.sh
# Docker:  USE_DOCKER=1 ./manual-tests/reset-db.sh
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

run_console() {
    if [[ "${USE_DOCKER:-0}" == "1" ]] || {
        command -v docker >/dev/null 2>&1 \
            && docker compose version >/dev/null 2>&1 \
            && docker compose -f "$ROOT_DIR/docker-compose.yml" ps -q --status running php-fpm 2>/dev/null | grep -q .
    }; then
        docker compose -f "$ROOT_DIR/docker-compose.yml" exec -T php-fpm php bin/console "$@"
    else
        php "$ROOT_DIR/server/bin/console" "$@"
    fi
}

echo "==> Dropping the public schema"
run_console doctrine:query:sql "DROP SCHEMA IF EXISTS public CASCADE"

echo "==> Recreating the public schema"
run_console doctrine:query:sql "CREATE SCHEMA public"

echo "==> Applying migrations"
run_console doctrine:migrations:migrate --no-interaction

echo "==> Database reset complete"
