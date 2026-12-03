# Internal API gateway: proxies /api to php-fpm over FastCGI.
# The public entrypoint and the Angular static files live in the `web` image.
FROM nginx:1.27-alpine

COPY docker/nginx/nginx.conf /etc/nginx/conf.d/default.conf
