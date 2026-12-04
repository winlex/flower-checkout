# flower-checkout — ручное тестирование скриптами

Скрипты лежат в `manual-tests/`. Это утилиты для воспроизводимой проверки API, запускаемые вне Docker: они не входят в Docker-образы и не нужны для работы приложения.

## Что проверяется

| Проверка | Скрипт | Суть |
|---|---|---|
| A | `test-idempotent-import.sh` | Повторный импорт не создаёт второй заказ и не меняет статус |
| B | `test-concurrent-import.sh` | Два одновременных импорта дают ровно один заказ |
| C | `test-release.sh` | Выдача идемпотентна, повторный импорт не сбрасывает `RELEASED` |

## Требования

- `bash`, `curl`, `jq`.
- PHP 8.2+ и Composer — для запуска без Docker.
- PostgreSQL 15+ — для запуска без Docker.
- Либо Docker + Docker Compose — для запуска через контейнеры.
- Файл `marketplace-order.json` в корне репозитория.
- Для режима без Docker должны существовать роль и БД `orders`, а `server/.env` должен содержать корректный `DATABASE_URL`.
- Для Docker-режима должны быть запущены `php-fpm`, `nginx` и `web` (`web` проксирует `/api` в `nginx`, а тот — в php-fpm).

## Формат входного файла

`marketplace-order.json` — это объект с массивом `orders`. API читает `orders[].id`
как внешний идентификатор, а `orders[].items` сохраняет как есть:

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

Поле `status` во входе игнорируется: новый заказ всегда создаётся в `NEW`,
перевести его в `RELEASED` может только `POST /api/orders/{id}/release`.

Проверить зависимости:

```bash
command -v bash curl jq php
```

Если `jq` не установлен:

```bash
sudo apt-get install -y jq
```

## Переменные окружения

| Переменная | По умолчанию | Назначение |
|---|---|---|
| `BASE_URL` | `http://127.0.0.1:8080` | Адрес API |
| `ORDER_FILE` | `<корень>/marketplace-order.json` | Файл заказа для импорта |
| `USE_DOCKER` | `0` | `1` — выполнять консольные команды через `docker compose exec php-fpm` |

Примеры:

```bash
BASE_URL=http://localhost:8080 ./manual-tests/test-release.sh
ORDER_FILE=/tmp/order.json ./manual-tests/test-idempotent-import.sh
USE_DOCKER=1 ./manual-tests/reset-db.sh
```

## Быстрый запуск всего этапа

Из корня репозитория:

```bash
./manual-tests/run-stage1-checks.sh
```

Что произойдёт:

1. Проверятся `curl`, `jq` и наличие файла заказа.
2. Будет сброшена схема БД и применены миграции.
3. Если по `BASE_URL` уже есть сервер — он будет использован.
4. Если сервера нет — запустится PHP-сервер без Docker:
   - адрес: `127.0.0.1:8080`;
   - 4 воркера через `PHP_CLI_SERVER_WORKERS=4`;
   - лог: `server/var/log/test-server.log`.
5. Последовательно выполнятся проверки A, B и C.
6. Запустятся PHPUnit-тесты.
7. БД будет очищена, а запущенный сервер — остановлен.

Ожидаемый финал:

```text
PASS: check A
PASS: check B (order MP-1001)
PASS: check C
OK (9 tests, 112 assertions)
PASS: stage 1 checks
```

### Вариант с Docker

Полная инструкция: [`docs/manual-testing-docker.md`](manual-testing-docker.md).

Поднимите стек:

```bash
docker compose up -d --build
BASE_URL=http://localhost:8080 USE_DOCKER=1 ./manual-tests/run-stage1-checks.sh
```

`web` — публичный вход на `localhost:8080`: он проксирует `/api` во внутренний `nginx`, а `nginx` — в `php-fpm:9000`. `USE_DOCKER=1` нужен, чтобы сброс БД выполнялся внутри php-fpm-контейнера. Если `php-fpm`, `nginx` или `web` не запущены, команда завершится ошибкой.

Скрипт `run-stage1-checks.sh` запускает PHPUnit, поэтому вне Docker нужны PHP и Composer (`server/vendor`). Если их нет, используйте ручные `curl`-сценарии из [`docs/manual-testing-docker.md`](manual-testing-docker.md).

## Запуск отдельных скриптов

### 1. Запустить сервер

В отдельном терминале:

```bash
cd "$(git rev-parse --show-toplevel)/server"
PHP_CLI_SERVER_WORKERS=4 php -S 127.0.0.1:8080 -t public public/index.php
```

Для проверки B важны именно несколько воркеров. С одним процессом запросы будут выполняться последовательно, и это будет не настоящая гонка.

### 2. Запустить нужный скрипт

В другом терминале:

```bash
cd "$(git rev-parse --show-toplevel)"

./manual-tests/test-idempotent-import.sh
./manual-tests/test-concurrent-import.sh
./manual-tests/test-release.sh
```

Каждый `test-*.sh` сам сбрасывает БД перед проверкой. Поэтому запускать их можно в любом порядке.

### 3. Сбросить БД отдельно

```bash
cd "$(git rev-parse --show-toplevel)"
./manual-tests/reset-db.sh
```

Через Docker:

```bash
USE_DOCKER=1 ./manual-tests/reset-db.sh
```

Скрипт удаляет схему `public` и создаёт её заново. **Все данные в БД будут потеряны.**

### 4. Запустить PHPUnit отдельно

```bash
cd "$(git rev-parse --show-toplevel)/server"
BASE_URL=http://127.0.0.1:8080 vendor/bin/phpunit
```

## Что делают скрипты

### `lib.sh`

Общая библиотека, не запускается сама:

- значения `BASE_URL`, `ORDER_FILE`;
- проверка зависимостей;
- `api_request` — HTTP-запрос через `curl`;
- `assert_status` — проверка HTTP-кода;
- `assert_json` — проверка JSON через `jq`;
- `json_get` — извлечение значения;
- `print_json` — форматированный вывод.

### `reset-db.sh`

1. Определяет режим: без Docker или Docker.
2. Выполняет:
   ```sql
   DROP SCHEMA IF EXISTS public CASCADE;
   CREATE SCHEMA public;
   ```
3. Применяет миграции:
   ```bash
   doctrine:migrations:migrate --no-interaction
   ```

### `test-idempotent-import.sh`

1. Сбрасывает БД.
2. Импортирует `marketplace-order.json`.
3. Проверяет `201`, `created`, статус `NEW`.
4. Импортирует тот же файл ещё раз.
5. Проверяет `200`, `existing`, что статус остался `NEW`.
6. Проверяет, что в `GET /api/orders` ровно один заказ.

### `test-concurrent-import.sh`

1. Сбрасывает БД.
2. Запускает два `POST /api/import` одновременно.
3. Проверяет, что получен один `201` и один `200`.
4. Проверяет, что один ответ содержит `created`, а второй — `existing`.
5. Проверяет, что в БД ровно один заказ со статусом `NEW`.

### `test-release.sh`

1. Сбрасывает БД.
2. Импортирует заказ.
3. Выдаёт его первый раз: `alreadyReleased: false`.
4. Выдаёт повторно: `alreadyReleased: true`.
5. Повторно импортирует заказ и проверяет, что статус остался `RELEASED`.
6. Проверяет `GET /api/orders/{id}`.
7. Проверяет, что выдача неизвестного заказа возвращает `404`.

### `run-stage1-checks.sh`

Оркестратор: сбрасывает БД, при необходимости запускает PHP-сервер без Docker, выполняет все три проверки, запускает PHPUnit, очищает БД и останавливает сервер.

## Ожидаемые ответы API

### Импорт

Первый раз:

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

Повторно:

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

### Выдача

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

Повторная выдача:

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

## Если что-то пошло не так

| Симптом | Что проверить |
|---|---|
| `Missing required command: jq` | Установить `jq` |
| `curl: (7) Failed to connect` | Сервер не запущен или неверный `BASE_URL` |
| `FAIL: expected HTTP 201, got 200` | БД не была сброшена или заказ уже существует |
| `FAIL: expected HTTP 200, got 404` | Неверный ID заказа или сервер смотрит в другую БД |
| Проверка B проходит, но гонки нет | Сервер запущен без `PHP_CLI_SERVER_WORKERS` |
| `reset-db.sh` падает на `DROP SCHEMA` | У пользователя БД нет прав владельца схемы |
| Docker-команды не работают | php-fpm-контейнер не запущен или нет `docker compose` |
| `Address already in use` | Порт 8080 занят: остановите старый сервер или задайте другой `BASE_URL` |

## Важно

- `reset-db.sh` и все `test-*.sh` **удаляют данные**.
- Скрипты не создают роль и БД `orders` — это делается на этапе окружения.
- Скрипты не входят в production-образы.
