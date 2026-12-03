# flower-checkout PHP-FPM image: Symfony 7 on PHP 8.3 FPM with PostgreSQL support.
# Build context is the repository root (see docker-compose.yml).

FROM composer:2 AS composer

FROM php:8.3-fpm-alpine

# Composer runs as root during the image build; allow its plugins (Flex/runtime)
# to run so that vendor/autoload_runtime.php is generated.
ENV COMPOSER_ALLOW_SUPERUSER=1

RUN apk add --no-cache libpq git unzip curl jq \
    && apk add --no-cache --virtual .build-deps $PHPIZE_DEPS postgresql-dev \
    && docker-php-ext-install pdo_pgsql \
    && apk del .build-deps

COPY --from=composer /usr/bin/composer /usr/bin/composer

WORKDIR /app

COPY server/ /app/
RUN composer install --no-dev --no-interaction --prefer-dist --no-progress \
        --optimize-autoloader --no-scripts \
    && mkdir -p var/cache var/log var/share \
    && chown -R www-data:www-data var \
    && chmod -R a+rX /app

COPY docker/php-fpm/entrypoint.sh /usr/local/bin/php-fpm-entrypoint
RUN chmod +x /usr/local/bin/php-fpm-entrypoint

ENTRYPOINT ["php-fpm-entrypoint"]
