# flower-checkout — ручное тестирование через терминал

Инструкция для проверки API без `manual-tests/`-скриптов: все действия выполняются вручную командами `curl`, `php bin/console` и `psql`.

Все команды ниже выполняются из корня репозитория, если не указано иное. Команды `cd "$(git rev-parse --show-toplevel)"` и `cd "$(git rev-parse --show-toplevel)/server"` работают из любого места внутри репозитория.

## 1. Что понадобится

- PHP 8.2+ с расширениями `pdo_pgsql`, `pgsql`, `xml`, `curl`.
- Composer.
- PostgreSQL 15+.
- `curl`.
- `jq` — опционально, для красивого вывода JSON. Без него смотрите сырой ответ `curl`.
- Файл `marketplace-order.json` в корне.
- Роль и БД `orders`; `server/.env` должен содержать корректный `DATABASE_URL`.

Входной файл — объект с массивом `orders`:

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

API читает `orders[].id` как внешний идентификатор и сохраняет `orders[].items`
как есть. Поле `status` во входе игнорируется: новый заказ всегда создаётся в
`NEW`, а `RELEASED` выставляется только выдачей.

Проверка:

```bash
php -v
psql --version
curl --version
jq --version
```

## 2. Подготовить базу данных

Сбросить схему и применить миграции:

```bash
cd "$(git rev-parse --show-toplevel)/server"

php bin/console doctrine:query:sql "DROP SCHEMA IF EXISTS public CASCADE"
php bin/console doctrine:query:sql "CREATE SCHEMA public"
php bin/console doctrine:migrations:migrate --no-interaction
```

Проверить, что таблица создана:

```bash
PGPASSWORD=orders psql -h 127.0.0.1 -U orders -d orders -c "\d orders"
```

Ожидается таблица `orders` с колонками:

- `id`;
- `external_id` с уникальным индексом;
- `status` с `CHECK (status IN ('NEW', 'RELEASED'))`;
- `items` типа `jsonb`;
- `created_at`, `updated_at`.

## 3. Запустить сервер

В отдельном терминале:

```bash
cd "$(git rev-parse --show-toplevel)/server"
PHP_CLI_SERVER_WORKERS=4 php -S 127.0.0.1:8080 -t public public/index.php
```

Важно:

- `public/index.php` передаётся как router-скрипт, иначе PHP-сервер не поймёт маршруты `/api/...`;
- `PHP_CLI_SERVER_WORKERS=4` нужен для проверки конкурентности. С одним процессом запросы будут выполняться последовательно.

Проверить, что API отвечает:

```bash
curl -i http://127.0.0.1:8080/api/orders
```

Ожидается:

```http
HTTP/1.1 200 OK
Content-Type: application/json
```

```json
{"orders":[]}
```

## 4. Проверка A — повторный импорт

### 4.1. Сбросить БД

В терминале с сервером можно не останавливать сервер, но сброс БД выполнить в другом терминале:

```bash
cd "$(git rev-parse --show-toplevel)/server"
php bin/console doctrine:query:sql "DROP SCHEMA IF EXISTS public CASCADE"
php bin/console doctrine:query:sql "CREATE SCHEMA public"
php bin/console doctrine:migrations:migrate --no-interaction
```

### 4.2. Первый импорт

```bash
cd "$(git rev-parse --show-toplevel)"
curl -i -X POST \
  -H 'Content-Type: application/json' \
  -H 'Accept: application/json' \
  --data-binary @marketplace-order.json \
  http://127.0.0.1:8080/api/import
```

Ожидается:

```http
HTTP/1.1 201 Created
```

```json
{
  "created": ["MP-1001"],
  "existing": [],
  "orders": [
    {
      "id": 1,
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

### 4.3. Второй импорт

Повторите тот же запрос:

```bash
curl -i -X POST \
  -H 'Content-Type: application/json' \
  -H 'Accept: application/json' \
  --data-binary @marketplace-order.json \
  http://127.0.0.1:8080/api/import
```

Ожидается:

```http
HTTP/1.1 200 OK
```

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

Статус должен остаться `NEW`.

### 4.4. Проверить список

```bash
curl -s http://127.0.0.1:8080/api/orders | jq .
```

Ожидается ровно один заказ:

```json
{
  "orders": [
    {
      "externalId": "MP-1001",
      "status": "NEW"
    }
  ]
}
```

## 5. Проверка B — одновременный импорт

### 5.1. Сбросить БД

```bash
cd "$(git rev-parse --show-toplevel)/server"
php bin/console doctrine:query:sql "DROP SCHEMA IF EXISTS public CASCADE"
php bin/console doctrine:query:sql "CREATE SCHEMA public"
php bin/console doctrine:migrations:migrate --no-interaction
```

### 5.2. Запустить два импорта одновременно

```bash
cd "$(git rev-parse --show-toplevel)"

curl -sS -o /tmp/import-1.json -w 'request 1: %{http_code}\n' \
  -X POST \
  -H 'Content-Type: application/json' \
  --data-binary @marketplace-order.json \
  http://127.0.0.1:8080/api/import &

curl -sS -o /tmp/import-2.json -w 'request 2: %{http_code}\n' \
  -X POST \
  -H 'Content-Type: application/json' \
  --data-binary @marketplace-order.json \
  http://127.0.0.1:8080/api/import &

wait

echo '--- response 1'
jq . /tmp/import-1.json
echo '--- response 2'
jq . /tmp/import-2.json
```

Ожидается:

- один запрос вернул `201`;
- второй запрос вернул `200`;
- в одном ответе `created: ["MP-1001"]`;
- во втором `existing: ["MP-1001"]`;
- порядок ответов не важен.

### 5.3. Проверить итоговое состояние

```bash
curl -s http://127.0.0.1:8080/api/orders | jq .
```

Ожидается ровно один заказ со статусом `NEW`.

Если оба запроса вернули `201` или в БД две строки — гарантия уникальности нарушена.

## 6. Проверка C — выдача

### 6.1. Сбросить БД и импортировать заказ

```bash
cd "$(git rev-parse --show-toplevel)/server"
php bin/console doctrine:query:sql "DROP SCHEMA IF EXISTS public CASCADE"
php bin/console doctrine:query:sql "CREATE SCHEMA public"
php bin/console doctrine:migrations:migrate --no-interaction

cd "$(git rev-parse --show-toplevel)"
curl -s -X POST \
  -H 'Content-Type: application/json' \
  --data-binary @marketplace-order.json \
  http://127.0.0.1:8080/api/import | jq .
```

Запомните ID из ответа. Для файла из репозитория это `MP-1001`:

```bash
ORDER_ID=MP-1001
```

### 6.2. Первая выдача

```bash
curl -i -X POST \
  -H 'Accept: application/json' \
  "http://127.0.0.1:8080/api/orders/$ORDER_ID/release"
```

Ожидается:

```http
HTTP/1.1 200 OK
```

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

### 6.3. Повторная выдача

```bash
curl -i -X POST \
  -H 'Accept: application/json' \
  "http://127.0.0.1:8080/api/orders/$ORDER_ID/release"
```

Ожидается:

```http
HTTP/1.1 200 OK
```

```json
{
  "result": "released",
  "alreadyReleased": true,
  "order": {
    "externalId": "MP-1001",
    "status": "RELEASED"
  }
}
```

### 6.4. Повторный импорт после выдачи

```bash
curl -i -X POST \
  -H 'Content-Type: application/json' \
  --data-binary @marketplace-order.json \
  http://127.0.0.1:8080/api/import
```

Ожидается:

```http
HTTP/1.1 200 OK
```

```json
{
  "created": [],
  "existing": ["MP-1001"],
  "orders": [
    {
      "externalId": "MP-1001",
      "status": "RELEASED"
    }
  ]
}
```

Статус должен остаться `RELEASED`.

### 6.5. Прочитать заказ

```bash
curl -s "http://127.0.0.1:8080/api/orders/$ORDER_ID" | jq .
```

Ожидается `status: "RELEASED"`.

### 6.6. Выдача неизвестного заказа

```bash
curl -i -X POST \
  -H 'Accept: application/json' \
  http://127.0.0.1:8080/api/orders/UNKNOWN-ORDER/release
```

Ожидается:

```http
HTTP/1.1 404 Not Found
```

```json
{"error":"Order not found."}
```

## 7. Запустить PHPUnit вручную

При запущенном сервере:

```bash
cd "$(git rev-parse --show-toplevel)/server"
BASE_URL=http://127.0.0.1:8080 vendor/bin/phpunit
```

Ожидается:

```text
OK (9 tests, 112 assertions)
```

PHPUnit-тесты используют уникальные ID, поэтому им не нужен пустой список заказов. Но сервер должен быть запущен.

## 8. Очистка

Остановить PHP-сервер:

```text
Ctrl+C
```

Сбросить БД в чистое состояние:

```bash
cd "$(git rev-parse --show-toplevel)/server"
php bin/console doctrine:query:sql "DROP SCHEMA IF EXISTS public CASCADE"
php bin/console doctrine:query:sql "CREATE SCHEMA public"
php bin/console doctrine:migrations:migrate --no-interaction
```

Удалить временные файлы:

```bash
rm -f /tmp/import-1.json /tmp/import-2.json
```

## 9. Если стек запущен в Docker

Полная инструкция: [`docs/manual-testing-docker.md`](manual-testing-docker.md).

Поднимите `db`, `php-fpm`, `nginx` и `web`:

```bash
docker compose up -d --build
```

API будет доступен через `web` на `localhost:8080`:

```bash
curl -i http://localhost:8080/api/orders
```

Консольные команды выполняются внутри php-fpm-контейнера:

```bash
docker compose exec -T php-fpm php bin/console doctrine:query:sql "DROP SCHEMA IF EXISTS public CASCADE"
docker compose exec -T php-fpm php bin/console doctrine:query:sql "CREATE SCHEMA public"
docker compose exec -T php-fpm php bin/console doctrine:migrations:migrate --no-interaction
```

`web` раздаёт Angular-админку на `http://localhost:8080/` и проксирует `/api` в `nginx` → `php-fpm:9000`. Проверка веб-интерфейса описана в [`docs/manual-testing-docker.md`](manual-testing-docker.md), раздел 7.

## 10. Частые проблемы

| Проблема | Решение |
|---|---|
| `curl: (7) Failed to connect` | Сервер не запущен или неверный порт |
| `404` на `/api/orders` | Сервер запущен без router-скрипта `public/index.php` |
| `500` при импорте | Смотреть `server/var/log/dev.log`; проверить `DATABASE_URL` |
| `could not find driver` | Не установлено расширение `pdo_pgsql` |
| `relation "orders" does not exist` | Не выполнены миграции |
| Проверка B не создаёт гонку | Запустить сервер с `PHP_CLI_SERVER_WORKERS=4` |
| `Address already in use` | Порт 8080 занят: остановить старый сервер или использовать другой порт |
| `jq: command not found` | Установить `jq` или убрать `| jq .` и смотреть сырой JSON |

## 11. Касса Qt

Сборка и запуск вне Docker при уже запущенном API:

```bash
cd "$(git rev-parse --show-toplevel)/pos"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
./build/flower-pos --api-base http://127.0.0.1:8080
```

Сценарии выдачи, имитации потери ответа и сверки описаны в
[`pos/README.md`](../pos/README.md). Отдельная инструкция для macOS:
[`docs/manual-testing-pos-macos.md`](manual-testing-pos-macos.md).
Интеграционный Qt Test:

```bash
cd "$(git rev-parse --show-toplevel)/pos"
QT_QPA_PLATFORM=offscreen FLOWER_API_BASE=http://127.0.0.1:8080 \
  ./build/tst-orders-model
```
