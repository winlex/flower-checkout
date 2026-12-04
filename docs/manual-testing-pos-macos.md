# flower-checkout — проверка кассы на macOS

Отдельная инструкция для macOS: как собрать Qt-кассу, подключить её к API и
проверить все сценарии этапа 3, включая закрытие окна во время запроса.

Касса — десктопное приложение и запускается **на macOS**, а не в Docker. API при
этом удобнее держать в Docker Desktop.

## 1. Что установить

Нужны:

- macOS 13+ (Apple Silicon или Intel);
- Xcode Command Line Tools;
- Homebrew;
- Docker Desktop;
- Qt 6.4+;
- CMake.

Установка:

```bash
xcode-select --install
brew install cmake qt
```

`jq` и `curl` нужны для проверок API:

```bash
brew install jq
```

Проверить версии:

```bash
cmake --version
"$(brew --prefix qt)/bin/qmake" -v
```

Ожидается Qt **6.4 или новее**. Если Homebrew установил Qt 5, установите
актуальный `qt`:

```bash
brew install qt
brew upgrade qt
```

## 2. Поднять API в Docker

Docker Desktop должен быть запущен.

Из корня репозитория:

```bash
cd flower-checkout
docker compose up -d --build
```

Проверить API:

```bash
curl -i http://localhost:8080/api/orders
```

Ожидается `200 OK` и JSON с массивом `orders`.

### Сбросить БД и импортировать заказ

Если в БД уже есть старый `MP-1001` в статусе `RELEASED`, начните с чистой схемы:

```bash
docker compose exec -T php-fpm php bin/console doctrine:query:sql \
  "DROP SCHEMA IF EXISTS public CASCADE"

docker compose exec -T php-fpm php bin/console doctrine:query:sql \
  "CREATE SCHEMA public"

docker compose exec -T php-fpm php bin/console doctrine:migrations:migrate --no-interaction
```

Импорт:

```bash
curl -s -X POST \
  -H 'Content-Type: application/json' \
  --data-binary @marketplace-order.json \
  http://localhost:8080/api/import | jq .
```

Ожидается `created: ["MP-1001"]` и статус `NEW`.

Проверка:

```bash
curl -s http://localhost:8080/api/orders/MP-1001 | jq .order.status
# "NEW"
```

## 3. Собрать кассу

```bash
cd pos
rm -rf build

export CMAKE_PREFIX_PATH="$(brew --prefix qt)"

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

Если CMake сам находит Qt, `CMAKE_PREFIX_PATH` можно не задавать.

Проверить бинарник:

```bash
ls -l build/flower-pos
```

Если вместо файла появился `flower-pos.app`, это нормально — запускайте его так:

```bash
open build/flower-pos.app --args --api-base http://localhost:8080
```

## 4. Запустить кассу

```bash
./build/flower-pos --api-base http://localhost:8080
```

Или через переменную окружения:

```bash
FLOWER_API_BASE=http://localhost:8080 ./build/flower-pos
```

В списке должен появиться `MP-1001` со статусом «Новый».

## 5. Проверка 1 — обычная выдача

1. Выберите `MP-1001`.
2. Нажмите **«Выдать заказ»**.
3. Во время запроса состояние — «Ожидание подтверждения…», кнопка неактивна.
   На localhost запрос очень быстрый, поэтому этот момент можно не увидеть.
4. После ответа статус — **«Выдан»**.

Проверить API:

```bash
curl -s http://localhost:8080/api/orders/MP-1001 | jq .order.status
# "RELEASED"
```

Откройте веб-админку `http://localhost:8080/` — в течение 5 секунд статус там
тоже станет «Выдан» (фоновый polling).

Повторная выдача идемпотентна:

```bash
curl -s -X POST http://localhost:8080/api/orders/MP-1001/release | jq .
# "alreadyReleased": true
```

## 6. Проверка 2 — потеря ответа

Нужен заказ в статусе `NEW`, поэтому сбросьте БД и импортируйте заказ заново
(раздел 2).

1. В кассе включите **«Имитировать потерю ответа»**.
2. Нажмите **«Выдать заказ»**.

Ожидается:

- касса показывает **«Результат неизвестен — сверьте с сервером»**;
- кнопка «Выдать заказ» неактивна;
- кнопка **«Сверить с сервером»** активна.

При этом на сервере выдача уже сохранена:

```bash
curl -s http://localhost:8080/api/orders/MP-1001 | jq .order.status
# "RELEASED"
```

Нажмите **«Сверить с сервером»** — касса покажет **«Выдан»** /
«Сверено: выдан».

### Если касса сразу показывает «Выдан»

Проверить nginx:

```bash
docker compose exec nginx grep -n "fastcgi_buffering" /etc/nginx/conf.d/default.conf
docker compose exec web grep -n "proxy_buffering" /etc/nginx/conf.d/default.conf
```

Должны быть строки `fastcgi_buffering off;` и `proxy_buffering off;`.

Проверить hook напрямую:

```bash
curl -i -X POST \
  -H 'X-Test-Fail: drop-response' \
  http://localhost:8080/api/orders/MP-1001/release
```

Ожидается ошибка транспорта (`curl: (18)`, `curl: (52)`) или `502`, но не
полный успешный JSON.

## 7. Проверка 3 — закрытие окна во время запроса

Чтобы успеть закрыть окно, искусственно задержим выдачу блокировкой строки в
PostgreSQL.

Чекбокс «Имитировать потерю ответа» для этого сценария лучше **выключить** —
проверяем именно закрытие окна.

### 7.1. Заблокировать строку заказа

В отдельном терминале:

```bash
docker compose exec db psql -U orders -d orders
```

Или извне Docker — БД опубликована на `127.0.0.1:5433`:

```bash
PGPASSWORD=orders psql -h 127.0.0.1 -p 5433 -U orders -d orders
```

Внутри `psql`:

```sql
BEGIN;

SELECT id, external_id, status
FROM orders
WHERE external_id = 'MP-1001'
FOR UPDATE;
```

Не закрывайте терминал: транзакция держит блокировку, и `UPDATE` выдачи будет
ждать.

### 7.2. Начать выдачу и закрыть окно

1. В кассе выберите `MP-1001`.
2. Нажмите «Выдать заказ».
3. Касса покажет «Ожидание подтверждения…», кнопка неактивна.
4. Нажмите красную кнопку закрытия окна.

На macOS приложение не завершится:

- окно скроется;
- в Dock останется точка под иконкой приложения;
- в строке меню справа появится иконка кассы.

### 7.3. Освободить блокировку

Вернитесь в `psql`:

```sql
COMMIT;
```

Сервер завершит выдачу.

### 7.4. Открыть кассу из строки меню

Нажмите на иконку кассы в menu bar → **«Открыть кассу»**.

Ожидается:

- заказ в статусе **«Выдан»**;
- результат уже находится в модели, хотя окно было закрыто.

Проверить API:

```bash
curl -s http://localhost:8080/api/orders/MP-1001 | jq .order.status
# "RELEASED"
```

Если иконки не видно, она может скрываться за «чёлкой» или другими иконками
menu bar. Зажмите `Cmd` и перетащите иконку в видимую область.

Если системный трей недоступен, касса специально не закроет окно до завершения
запроса — это запасное поведение, чтобы результат не потерялся.

### 7.5. Вариант одной командой

Вместо интерактивного `psql` можно задержать блокировку на 20 секунд:

```bash
docker compose exec db psql -U orders -d orders -c \
"BEGIN;
 SELECT id FROM orders WHERE external_id = 'MP-1001' FOR UPDATE;
 SELECT pg_sleep(20);
 COMMIT;"
```

Запустите команду, затем в течение 20 секунд нажмите «Выдать заказ» и закройте
окно. После `pg_sleep` блокировка снимется, и запрос завершится.

## 8. Проверка 4 — полное завершение приложения

1. Сбросьте БД и импортируйте `MP-1001` как `NEW`.
2. Снова заблокируйте строку через `psql` (раздел 7.1).
3. Нажмите «Выдать заказ» в кассе.
4. Закройте окно.
5. Из иконки в menu bar выберите **«Выход»** (или нажмите `Cmd+Q`).
6. В `psql` выполните `COMMIT;`.
7. Проверьте API:

   ```bash
   curl -s http://localhost:8080/api/orders/MP-1001 | jq .order.status
   ```

   Ожидается `RELEASED`: запрос уже был отправлен, и сервер завершил его после
   снятия блокировки.

8. Запустите кассу снова:

   ```bash
   ./build/flower-pos --api-base http://localhost:8080
   ```

Первый `GET /api/orders` восстановит фактическое состояние с сервера — заказ
будет «Выдан».

## 9. Автоматические проверки

API должен быть запущен.

```bash
cd pos
FLOWER_API_BASE=http://localhost:8080 ./build/tst-orders-model
```

Ожидается:

```text
Totals: 4 passed, 0 failed
```

Или через CTest:

```bash
ctest --test-dir build --output-on-failure
```

Тест проверяет обычную выдачу, потерянный ответ, сверку и восстановление
состояния после «перезапуска» модели.

## Ссылки

- Сборка и общие сценарии кассы: [`pos/README.md`](../pos/README.md)
- Проверка API через Docker: [`docs/manual-testing-docker.md`](manual-testing-docker.md)
- Проверка API через терминал: [`docs/manual-testing-terminal.md`](manual-testing-terminal.md)
