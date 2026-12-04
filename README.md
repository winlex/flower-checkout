# flower-checkout

Тестовое задание Senior Fullstack: импорт заказа с маркетплейса в веб-админке,
выдача заказа на кассе Qt и гарантии целостности на уровне PostgreSQL.

Стек: **Symfony 7 / PHP 8.3**, **PostgreSQL 16**, **Angular**, **Qt 6 / C++**.
Серверная часть поднимается одной командой через **Docker Compose**.

## Скриншоты

<details open>
<summary>Веб-админка</summary>

![Веб-админка: заказов пока нет](resources/web-empty.png)

![Веб-админка: импортированный заказ MP-1001](resources/web-order.png)

</details>

<details open>
<summary>Касса Qt</summary>

![Касса: заказ готов к выдаче](resources/checkout-new.png)

![Касса: заказ выдан](resources/checkout-released.png)

</details>

<details>
<summary>Docker Compose</summary>

![Четыре контейнера: db, php-fpm, nginx, web](resources/docker-ps.png)

</details>

## Что умеет

- **Импорт заказа** из `marketplace-order.json` через веб-админку (`POST /api/import`).
- **Идемпотентный импорт**: повторная загрузка того же заказа не создаёт дубль
  и не сбрасывает статус; веб показывает «Заказ уже был импортирован».
- **Выдача заказа** на кассе Qt (`POST /api/orders/{id}/release`), идемпотентная
  и атомарная.
- **Сверка состояния** после потери ответа: касса показывает «Результат
  неизвестен» и предлагает «Сверить с сервером».
- **Автообновление веба** каждые 5 секунд: выдача, сделанная на кассе, появляется
  в админке без перезагрузки.

## Структура репозитория

```text
flower-checkout/
├── README.md               # этот файл: запуск, проверки, гарантии, ограничения
├── PLAN.md                 # план реализации и технические решения
├── docker-compose.yml      # db + php-fpm + nginx + web
├── marketplace-order.json  # входной контракт: заказ MP-1001
├── resources/              # скриншоты веб-админки, кассы и Docker
├── server/                 # Symfony 7: API, репозиторий, миграции, PHPUnit
├── web/                    # Angular: импорт и таблица заказов
├── pos/                    # Qt 6 / C++: касса
├── docker/                 # Dockerfile и nginx-конфиги
├── docs/                   # инструкции по проверкам и результаты прогонов
└── manual-tests/           # скрипты проверок A/B/C и сброса БД
```

## Быстрый старт

### 1. Серверная часть (Docker)

```bash
docker compose up --build
```

Откройте <http://localhost:8080/>. Поднимаются четыре сервиса:

| Сервис | Назначение |
|---|---|
| `db` | PostgreSQL 16, том `db-data`, healthcheck `pg_isready` |
| `php-fpm` | Symfony 7 на PHP 8.3; entrypoint применяет миграции и запускает FPM |
| `nginx` | внутренний API-gateway: `/api` → `php-fpm:9000`, наружу не публикуется |
| `web` | публичный вход: статика Angular + проксирование `/api` в `nginx` |

Публичные порты: `8080` (веб) и `127.0.0.1:5433` (PostgreSQL — только для
отладки и `psql`; приложение ходит в `db:5432` внутри сети Compose).

Остановить стек:

```bash
docker compose down          # данные БД сохраняются в томе
docker compose down -v       # удалить и данные
```

### 2. Касса (Qt, вне Docker)

Qt-приложению нужен дисплей (X11/Wayland), поэтому оно запускается на машине,
а не в контейнере.

```bash
# Debian/Ubuntu
sudo apt-get install -y build-essential cmake qt6-base-dev

cd pos
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
./build/flower-pos --api-base http://localhost:8080
```

macOS и пошаговые сценарии (потеря ответа, закрытие окна, трей):
[`docs/manual-testing-pos-macos.md`](docs/manual-testing-pos-macos.md).

## Основной сценарий

1. Откройте <http://localhost:8080/> и нажмите **«Загрузить заказ»**, выберите
   `marketplace-order.json` — веб покажет «Заказ создан», в таблице появится
   `MP-1001` со статусом «Новый».
2. Загрузите тот же файл ещё раз — «Заказ уже был импортирован (статус: Новый)»,
   второй строки не появляется.
3. В кассе выберите `MP-1001` и нажмите **«Выдать заказ»** — статус станет
   «Выдан».
4. В течение 5 секунд веб-админка сама обновит статус на «Выдан».
5. Повторный импорт после выдачи не сбрасывает статус: заказ остаётся «Выдан».

## Автоматические проверки

Все проверки ниже запускаются командами и завершаются с ненулевым кодом при
ошибке, поэтому подходят для CI.

### Что понадобится

- Docker + Docker Compose — для API.
- PHP 8.2+ и Composer, установленные зависимости `server/vendor` — PHPUnit
  запускается с хоста (в образ php-fpm dev-зависимости не ставятся).
- Node.js и `web/node_modules` — тесты Angular.
- Qt 6.4+, CMake 3.21+, C++17 — тесты кассы.

### 1. API и PHPUnit — проверки A/B/C

`manual-tests/run-stage1-checks.sh` — оркестратор: сбрасывает БД, при
необходимости поднимает нативный PHP-сервер с 4 воркерами, выполняет проверки
A/B/C по живому HTTP API, запускает PHPUnit и очищает БД.

С Docker-стеком:

```bash
docker compose up -d --build
(cd server && composer install)
BASE_URL=http://localhost:8080 USE_DOCKER=1 ./manual-tests/run-stage1-checks.sh
```

Без Docker (нужны PHP, Composer, PostgreSQL и настроенный `DATABASE_URL`):

```bash
./manual-tests/run-stage1-checks.sh
```

Ожидаемый вывод:

```text
PASS: check A
PASS: check B (order MP-1001)
PASS: check C
OK (9 tests, 112 assertions)
PASS: stage 1 checks
```

`check A` — повторный импорт не создаёт дубль и не меняет статус;
`check B` — два одновременных импорта дают ровно один заказ;
`check C` — выдача идемпотентна, повторный импорт не сбрасывает `RELEASED`.

### 2. Angular — юнит-тесты

Бэкенд не нужен: тесты работают на моках.

```bash
cd web
npm ci
npm test -- --watch=false
```

Ожидается:

```text
Test Files  2 passed (2)
     Tests  9 passed (9)
```

### 3. Qt — интеграционные тесты против живого API

Нужен запущенный API на `http://127.0.0.1:8080` (стек из шага 1). CTest сам
выставляет `QT_QPA_PLATFORM=offscreen` и `FLOWER_API_BASE`:

```bash
cd pos
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
ctest --test-dir build --output-on-failure
```

Ожидается:

```text
1/1 Test #1: pos-model-live-api ...............   Passed
100% tests passed, 0 tests failed out of 1
```

Тест проверяет обычную выдачу, потерянный ответ, сверку и восстановление
состояния после «перезапуска» модели. Если API недоступен, тест помечается
`SKIP`, а не падает, — для полноценной проверки API должен быть запущен.

### Полный прогон одной последовательностью

```bash
set -e

docker compose up -d --build
(cd server && composer install)
BASE_URL=http://localhost:8080 USE_DOCKER=1 ./manual-tests/run-stage1-checks.sh

(cd web && npm ci && npm test -- --watch=false)

(cd pos \
  && cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  && cmake --build build -j"$(nproc)" \
  && ctest --test-dir build --output-on-failure)

docker compose down
```

### Итог

| Набор | Что проверяет | Признак успеха |
|---|---|---|
| `run-stage1-checks.sh` | проверки A/B/C + PHPUnit | `PASS: stage 1 checks` |
| `npm test` | Angular: импорт, баннеры, статусы | `9 passed` |
| `ctest` | Qt: выдача, потеря ответа, сверка, восстановление | `100% tests passed` |

Ручные сценарии кассы (потеря ответа, закрытие окна, трей) и `curl`-проверки —
в [`pos/README.md`](pos/README.md), [`docs/manual-testing-docker.md`](docs/manual-testing-docker.md)
и [`docs/manual-testing-pos-macos.md`](docs/manual-testing-pos-macos.md).

## Где обеспечиваются гарантии

Гарантии реализованы в БД, а не в приложении: конкурентные HTTP-запросы не могут
обойти уникальный индекс и `compare-and-set`.

| Гарантия | Где | Как |
|---|---|---|
| Один заказ на внешний ID | `server/migrations/Version20261203090000.php`, `server/src/Repository/OrderRepository.php::import()` | `UNIQUE(external_id)` + `INSERT ... ON CONFLICT (external_id) DO NOTHING`; `rowCount` отличает создание от «уже есть» |
| Два одновременных импорта → ровно один заказ | тот же уникальный индекс + транзакция импорта | PostgreSQL сериализует вставки по индексу: вторая получает конфликт и `DO NOTHING` |
| Импорт не сбрасывает «Выдан» | `OrderRepository::import()` | `DO NOTHING`, а не `DO UPDATE`; статус существующей строки не пишется |
| Выдача атомарна и идемпотентна | `OrderRepository::release()` | один SQL: `UPDATE ... WHERE status = 'NEW' RETURNING ...` + чтение через CTE; второй запрос возвращает `alreadyReleased: true` |
| Потеря ответа не скрывает факт выдачи | `server/src/Controller/OrderController.php::release()` + `pos/src/orders_model.cpp` | сервер коммитит выдачу и обрывает тело ответа; касса показывает «Результат неизвестен» и сверяется через `GET /api/orders/{id}` |
| Закрытие окна не теряет результат | `pos/src/orders_model.cpp`, `pos/src/api_client.cpp` | ответ привязан к модели заказов, а не к окну; после перезапуска состояние восстанавливается первым `GET /api/orders` |

Ссылки на код и пояснения к каждой гарантии — в [`PLAN.md`](PLAN.md), §4.

## Ключевые решения

- **Гарантии на уровне БД.** Уникальный индекс и условный `UPDATE` работают при
  любом числе воркеров php-fpm и при прямых вызовах API, а не только в одном
  процессе приложения.
- **Импорт не обновляет статус.** `ON CONFLICT DO NOTHING` исключает потерю
  «Выдан» при повторной загрузке.
- **Один атомарный запрос на выдачу.** Нет read-modify-write и потерянных
  обновлений; `alreadyReleased` вычисляется в том же запросе.
- **Позиции заказа хранятся как JSONB «как есть».** Контракт маркетплейса
  (`sku`, `name`, `qty`) не теряется.
- **Входной `status` игнорируется.** Новый заказ всегда `NEW`; перевести в
  `RELEASED` может только выдача.
- **Веб-админка обновляется polling-ом раз в 5 секунд.** Этого достаточно, чтобы
  увидеть выдачу с кассы без WebSocket-инфраструктуры.
- **Qt вне Docker.** Кассе нужен дисплей; API при этом может быть как в Docker,
  так и запущен напрямую.

## Оставленные ограничения

- Нет авторизации и разграничения доступа.
- Один преднастроенный магазин и один заказ `MP-1001` из задания.
- Статусы только `NEW` / `RELEASED`; других состояний и обратных переходов нет.
- Нет мобильной вёрстки, тарифов, фильтров и поиска — вне рамок задания.
- Qt-касса требует дисплей и системный трей; в Docker не запускается.
- Заголовок `X-Test-Fail: drop-response` — тестовый hook для демонстрации потери
  ответа, в обычных запросах не используется.
- Порт `5433` публикуется только для отладки БД; приложение использует
  внутренний `db:5432`.

## Документация

- [`PLAN.md`](PLAN.md) — план, архитектура, гарантии, риски.
- [`docs/manual-testing-docker.md`](docs/manual-testing-docker.md) — проверка
  через Docker, `curl`-сценарии, веб и Qt.
- [`docs/manual-testing-scripts.md`](docs/manual-testing-scripts.md) — скрипты
  `manual-tests/` и переменные окружения.
- [`docs/manual-testing-terminal.md`](docs/manual-testing-terminal.md) — ручная
  проверка API без скриптов.
- [`docs/manual-testing-pos-macos.md`](docs/manual-testing-pos-macos.md) —
  пошаговая проверка кассы на macOS.
- [`pos/README.md`](pos/README.md) — сборка кассы и сценарии Qt.
- [`web/README.md`](web/README.md) — разработка и тесты Angular.
