# flower-checkout — проверка через Docker на любой машине

Инструкция для этапа 1: поднять `php-fpm`, `nginx`, `web` и `db` в Docker и проверить API извне Docker. PHP, Composer и PostgreSQL вне контейнеров не нужны — достаточно Docker.

## Как устроено

```text
снаружи :8080 -> web :80 (Angular/заглушка + /api) -> nginx :80 -> php-fpm :9000 -> db :5432
```

- `web` — публичный вход: раздаёт статику Angular (на этапе 1 — заглушку) и проксирует `/api` во внутренний `nginx`.
- `nginx` — внутренний API-gateway: принимает HTTP и передаёт `/api` в php-fpm по FastCGI.
- `php-fpm` — Symfony на PHP-FPM. Он не отдаёт HTTP, только FastCGI на `9000`.
- `db` — PostgreSQL.

`nginx` не публикует порт наружу: снаружи виден только `web` на `8080`. В Kubernetes-поде nginx и php-fpm часто делят `localhost`; в Docker Compose у контейнеров разные network namespace, поэтому `web` обращается к gateway по имени сервиса `nginx`.

## 1. Что нужно

- Docker Engine или Docker Desktop.
- Docker Compose v2 (`docker compose`, не `docker-compose`).
- Свободный порт `8080`.
- Git для клонирования репозитория.

Проверка:

```bash
docker --version
docker compose version
```

## 2. Клонировать репозиторий

```bash
git clone <URL_РЕПОЗИТОРИЯ> flower-checkout
cd flower-checkout
```

Все команды ниже выполняются из корня репозитория.

## 3. Запустить стек

```bash
docker compose up -d --build
```

Что произойдёт:

1. Поднимется `db` и пройдёт healthcheck.
2. Соберётся `php-fpm`.
3. Entrypoint php-fpm применит миграции Doctrine.
4. Соберётся `nginx` (API-gateway) и запустится после healthy php-fpm.
5. Соберётся `web` и запустится после healthy `nginx`.
6. API станет доступен на `http://localhost:8080/api/...`.

Проверить состояние:

```bash
docker compose ps
```

Проверить API:

```bash
curl -i http://localhost:8080/api/orders
```

Ожидается:

```http
HTTP/1.1 200 OK
Content-Type: application/json
```

```json
{"orders":[]}
```

Сейчас `web` отдаёт заглушку на `/` и API на `/api/`. Angular появится на этапе 2 в этом же сервисе `web`; команда запуска не изменится.

### Формат `marketplace-order.json`

API читает `orders[].id` как внешний идентификатор и сохраняет `orders[].items`
как есть (`sku`, `name`, `qty`). Поле `status` во входе игнорируется: новый заказ
всегда создаётся в `NEW`.

```json
{
  "orders": [
    {
      "id": "MP-1001",
      "status": "NEW",
      "items": [
        {
          "sku": "B-101",
          "name": "Букет «Нежность»",
          "qty": 1
        }
      ]
    }
  ]
}
```

## 4. Проверка A — повторный импорт

### 4.1. Первый импорт

```bash
curl -i -X POST \
  -H 'Content-Type: application/json' \
  -H 'Accept: application/json' \
  --data-binary @marketplace-order.json \
  http://localhost:8080/api/import
```

Ожидается `201 Created`:

```json
{
  "created": ["MP-1001"],
  "existing": [],
  "orders": [
    {
      "externalId": "MP-1001",
      "status": "NEW",
      "items": [
        {
          "sku": "B-101",
          "name": "Букет «Нежность»",
          "qty": 1
        }
      ]
    }
  ]
}
```

### 4.2. Второй импорт

Повторите тот же запрос. Ожидается `200 OK`:

```json
{
  "created": [],
  "existing": ["MP-1001"],
  "orders": [
    {
      "externalId": "MP-1001",
      "status": "NEW",
      "items": [
        {
          "sku": "B-101",
          "name": "Букет «Нежность»",
          "qty": 1
        }
      ]
    }
  ]
}
```

Статус должен остаться `NEW`, второй заказ не создаётся.

### 4.3. Проверить список

```bash
curl -s http://localhost:8080/api/orders | jq .
```

Ожидается ровно один заказ.

> Если `jq` не установлен вне контейнеров, уберите `| jq .` или установите `jq`. Внутри контейнера `php-fpm` он есть.

## 5. Проверка B — одновременный импорт

Сбросьте БД (раздел 7), затем:

```bash
curl -sS -o /tmp/import-1.json -w 'request 1: %{http_code}\n' \
  -X POST -H 'Content-Type: application/json' \
  --data-binary @marketplace-order.json \
  http://localhost:8080/api/import &

curl -sS -o /tmp/import-2.json -w 'request 2: %{http_code}\n' \
  -X POST -H 'Content-Type: application/json' \
  --data-binary @marketplace-order.json \
  http://localhost:8080/api/import &

wait

jq . /tmp/import-1.json
jq . /tmp/import-2.json
curl -s http://localhost:8080/api/orders | jq .
```

Ожидается:

- один запрос вернул `201`, второй — `200`;
- в одном ответе `created: ["MP-1001"]`, во втором `existing: ["MP-1001"]`;
- в БД ровно один заказ.

В Docker запросы реально параллельны: `web` передаёт их в `nginx`, `nginx` — в php-fpm, у которого несколько воркеров (`FPM_PM_MAX_CHILDREN=5`).

## 6. Проверка C — выдача

Сбросьте БД и импортируйте заказ:

```bash
curl -s -X POST \
  -H 'Content-Type: application/json' \
  --data-binary @marketplace-order.json \
  http://localhost:8080/api/import | jq .

ORDER_ID=MP-1001
```

### 6.1. Первая выдача

```bash
curl -i -X POST \
  -H 'Accept: application/json' \
  "http://localhost:8080/api/orders/$ORDER_ID/release"
```

Ожидается `200 OK`:

```json
{
  "result": "released",
  "alreadyReleased": false,
  "order": {
    "externalId": "MP-1001",
    "status": "RELEASED"
  }
}
```

### 6.2. Повторная выдача

```bash
curl -i -X POST \
  -H 'Accept: application/json' \
  "http://localhost:8080/api/orders/$ORDER_ID/release"
```

Ожидается `200 OK` и `alreadyReleased: true`.

### 6.3. Повторный импорт после выдачи

```bash
curl -i -X POST \
  -H 'Content-Type: application/json' \
  --data-binary @marketplace-order.json \
  http://localhost:8080/api/import
```

Ожидается `200 OK`, `existing: ["MP-1001"]`, статус `RELEASED`.

### 6.4. Неизвестный заказ

```bash
curl -i -X POST \
  -H 'Accept: application/json' \
  http://localhost:8080/api/orders/UNKNOWN-ORDER/release
```

Ожидается `404 Not Found`.

## 7. Сбросить БД

```bash
docker compose exec -T php-fpm php bin/console doctrine:query:sql \
  "DROP SCHEMA IF EXISTS public CASCADE"

docker compose exec -T php-fpm php bin/console doctrine:query:sql \
  "CREATE SCHEMA public"

docker compose exec -T php-fpm php bin/console doctrine:migrations:migrate --no-interaction
```

Внимание: это удаляет все данные в схеме `public`.

## 8. Зайти в контейнер php-fpm

```bash
docker compose exec php-fpm sh
```

Внутри доступны `php`, `curl` и `jq`:

```bash
# Проверить API через публичный web
curl -s http://web/api/orders | jq .

# Или напрямую через внутренний API-gateway
curl -s http://nginx/api/orders | jq .

# Посмотреть заказы в БД
php bin/console doctrine:query:sql \
  "SELECT id, external_id, status FROM orders ORDER BY id"

# Проверить миграции
php bin/console doctrine:migrations:status

exit
```

Почему не `curl http://localhost` изнутри php-fpm: `php-fpm` слушает только `9000`, а `nginx` и `web` — отдельные контейнеры. В Kubernetes-поде контейнеры делят `localhost`, поэтому там `curl localhost` работал бы. В Compose используйте имя сервиса: `web` (публичный вход) или `nginx` (API-gateway).

## 9. PHPUnit

PHPUnit-тесты используют живой HTTP API. Их можно запустить вне Docker, если есть PHP и Composer:

```bash
cd server
composer install
BASE_URL=http://localhost:8080 vendor/bin/phpunit
```

Ожидается:

```text
OK (8 tests, 98 assertions)
```

Если PHP/Composer вне Docker нет, для Docker-проверки достаточно сценариев A/B/C через `curl` из разделов 4–6.

## 10. Логи и остановка

```bash
# Статус
docker compose ps

# Логи
docker compose logs -f php-fpm nginx web db

# Остановить, сохранив БД
docker compose down

# Остановить и удалить БД вместе с томом
docker compose down -v
```

`down` без `-v` сохраняет том `flower-checkout_db-data`.

## 11. Этап 2: Angular и сеть

На этапе 2 в `docker/web/Dockerfile` добавится сборка Angular:

```text
browser -> web :8080
              ├── /        -> статика Angular
              └── /api/    -> nginx -> php-fpm:9000
```

`web` — публичный вход и статика, `nginx` — внутренний API-gateway. Фронтенд не ходит в php-fpm напрямую. Angular обращается к относительному `/api/...`, браузер отправляет запрос на тот же `localhost:8080`, `web` проксирует его в `nginx`, а тот — в php-fpm. Поэтому:

- нет CORS;
- один публичный порт;
- фронт и API на одном origin;
- команда запуска остаётся `docker compose up --build`.

## 12. Если что-то пошло не так

| Симптом | Причина / решение |
|---|---|
| `port is already allocated` на `8080` | Порт занят. Остановите старый стек (`docker compose down`) или другой процесс на `8080` |
| `Cannot connect to the Docker daemon` | Docker не запущен. Запустите Docker Desktop / `systemctl start docker` |
| `php-fpm` не становится healthy | `docker compose logs php-fpm`; чаще всего ошибка миграций или подключения к `db` |
| `nginx` не становится healthy | `docker compose logs nginx php-fpm`; проверьте, что php-fpm healthy |
| `web` не становится healthy | `docker compose logs web nginx`; проверьте, что nginx healthy |
| `curl: (7) Failed to connect` | Стек не запущен или неверный порт |
| `Permission denied` на `manual-tests/*.sh` | `chmod +x manual-tests/*.sh`; на Windows клонируйте с LF (в репозитории есть `.gitattributes`) |
| `jq: command not found` вне Docker | Установите `jq` или уберите `| jq .` |
| Тесты идут последовательно, гонки нет | Проверяйте через `web`, а не через `php -S` с одним воркером; в php-fpm несколько воркеров |
| Хочу начать с чистой БД | `docker compose down -v`, затем снова `up` |
| Нужно посмотреть БД | `docker compose exec -T php-fpm php bin/console doctrine:query:sql "SELECT id, external_id, status FROM orders ORDER BY id"` |

## 13. Ограничения

- `marketplace-order.json` в репозитории — валидный входной контракт с заказом `MP-1001`. API читает `orders[].id` и `orders[].items`; для совместимости также поддерживаются алиасы `external_id`, `externalId`, `order_id`, `orderId`, `number`.
- На этапе 1 `web` отдаёт заглушку на `/`; настоящий Angular появится на этапе 2.
- Для этапа 1 не нужен Qt и не нужен Angular.
