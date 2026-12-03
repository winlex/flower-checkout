# Public web entrypoint: builds the Angular application and serves it with nginx.
# `/api` is proxied to the internal API gateway (nginx -> php-fpm), so the
# browser talks to a single origin and no CORS configuration is needed.

FROM node:24-alpine AS build

WORKDIR /app

# Install dependencies first so Docker can cache this layer between source edits.
COPY web/package.json web/package-lock.json ./
RUN npm ci --no-audit --no-fund

COPY web/ ./
RUN npm run build -- --configuration production

FROM nginx:1.27-alpine

COPY docker/web/nginx.conf /etc/nginx/conf.d/default.conf
COPY --from=build /app/dist/web/browser /usr/share/nginx/html
