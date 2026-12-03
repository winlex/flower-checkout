# Public web entrypoint: serves the Angular build and proxies /api to the API gateway.
#
# Stage 1 has no Angular sources yet, so the image serves a placeholder page.
# Stage 2 will replace this Dockerfile with a multi-stage Node build of web/.
FROM nginx:1.27-alpine

COPY docker/web/nginx.conf /etc/nginx/conf.d/default.conf
COPY docker/web/placeholder/ /usr/share/nginx/html/
