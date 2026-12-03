# Web image: build the Angular app, then serve it with nginx and proxy /api to php-fpm.
# Build context is the repository root (see docker-compose.yml).

FROM node:24-alpine AS build

WORKDIR /app

COPY web/package.json web/package-lock.json ./
RUN npm ci

COPY web/ ./
RUN npm run build

FROM nginx:1.27-alpine

COPY docker/web/nginx.conf /etc/nginx/conf.d/default.conf
COPY --from=build /app/dist/web/browser /usr/share/nginx/html
