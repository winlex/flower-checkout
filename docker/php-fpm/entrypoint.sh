#!/bin/sh
# PHP-FPM entrypoint: apply Doctrine migrations once, then start php-fpm.
set -eu

# Keep the FPM pool size configurable (needed for the concurrent-import check).
: "${FPM_PM_MAX_CHILDREN:=5}"
sed -i "s/^pm\.max_children[[:space:]]*=.*/pm.max_children = ${FPM_PM_MAX_CHILDREN}/" \
    /usr/local/etc/php-fpm.d/www.conf

php bin/console doctrine:migrations:migrate --no-interaction --allow-no-migration

# The migration command may create cache/log files as root; FPM workers run as www-data.
chown -R www-data:www-data var

# Allow one-off commands, e.g.:
#   docker compose run --rm php-fpm php bin/console doctrine:query:sql "..."
if [ "$#" -gt 0 ]; then
    exec "$@"
fi

exec php-fpm
