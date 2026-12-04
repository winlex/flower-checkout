# flower-checkout — план реализации: импорт заказа в вебе и выдача на кассе

Тестовое задание Senior Fullstack. Стек: **Symfony 7 / PHP 8.3 + PostgreSQL** (бэкенд),
**Angular** (веб-админка), **Qt 6/C++** (касса). Всё разворачивается через **Docker Compose**.

## 1. Архитектура и структура репозитория

```
flower-checkout/
├── README.md               # запуск (docker compose), шаги проверок, гарантии
├── PLAN.md                 # этот план
├── docker-compose.yml      # оркестрация всего стека
├── marketplace-order.json  # исходные данные (приложены к заданию)
├── server/                 # Symfony 7 (API + миграции Doctrine)
│   ├── migrations/         # миграции БД (единственный источник схемы)
│   ├── src/Controller/     # ImportController, OrderController
│   ├── src/Repository/     # OrderRepository (импорт, выдача)
│   └── tests/              # интеграционные тесты гарантий
├── docker/
│   ├── php-fpm/Dockerfile  # php:8.3-fpm + pdo_pgsql
│   ├── nginx/              # API-gateway: /api -> php-fpm:9000 (внутренний)
│   │   ├── Dockerfile
│   │   └── nginx.conf
│   └── web/                # nginx: сборка и статика Angular + /api -> nginx
│       ├── Dockerfile
│       └── nginx.conf
├── web/                    # Angular
├── pos/                    # Qt 6 / CMake
├── resources/              # скриншоты веб-админки, кассы и Docker
├── docs/                   # инструкции по ручному тестированию
│   ├── manual-testing-scripts.md
│   ├── manual-testing-terminal.md
│   ├── manual-testing-docker.md
│   └── manual-testing-pos-macos.md
└── manual-tests/           # reset-db.sh, test-*.sh, run-stage1-checks.sh
```

Приложение — `flower-checkout`. Один преднастроенный магазин, один заказ `MP-1001`
из `marketplace-order.json`.
Авторизация, тарифы, фильтры, мобильная вёрстка — вне задания.

## 2. Docker-стек: что в контейнерах и почему

```yaml
services:
  db:        # postgres:16-alpine, том data, healthcheck pg_isready
  php-fpm:   # php:8.3-fpm (Symfony), entrypoint: doctrine migrations:migrate → php-fpm
  nginx:     # внутренний API-gateway: /api → php-fpm:9000 (FastCGI)
  web:       # публичный вход: статика Angular + /api → nginx
```

Часть на Qt (касса) запускается отдельно после старта Docker.

Запуск одной командой: `docker compose up --build`.

## 3. Формат API

REST over JSON, Symfony 7 (routing в контроллерах), Doctrine DBAL/ORM.

| Метод | Путь | Назначение |
|---|---|---|
| `POST` | `/api/import` | Импорт файла заказа (тело — содержимое `marketplace-order.json`) |
| `GET` | `/api/orders` | Список заказов (для обоих клиентов) |
| `GET` | `/api/orders/{id}` | Текущее состояние одного заказа (для сверки в Qt) |
| `POST` | `/api/orders/{id}/release` | Выдача заказа, идемпотентная |

Входной контракт (`marketplace-order.json`):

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
как есть (`sku`, `name`, `qty`). Поле `status` во входе игнорируется: новый заказ
всегда создаётся в `NEW`, а перевести его в `RELEASED` может только выдача.

Ответы импорта (создание отличимо от «уже известен»):
- `201 { "created": ["MP-1001"], "existing": [] }` — заказ создан;
- `200 { "created": [], "existing": ["MP-1001"] }` — заказ уже был импортирован,
  в ответе возвращается **текущий статус** (веб сразу показывает «Выдан» после повторного импорта);
- `400` — невалидный JSON; `500` — ошибка сервера.

Ответы выдачи:
- `200 { "result": "released", "alreadyReleased": bool, "order": {...} }` —
  повторная выдача возвращает тот же результат, флаг сообщает, была ли она первой;
- `404` — заказ неизвестен (выдача только существующего заказа).

Коды: `NEW` ↔ «Новый», `RELEASED` ↔ «Выдан» (маппинг на русский — на клиентах).

## 4. Хранилище и гарантии на сервере (ключевое место задания)

Миграция Doctrine (`server/migrations/…`) создаёт:

```sql
CREATE TABLE orders (
    id            BIGSERIAL PRIMARY KEY,
    external_id   TEXT NOT NULL UNIQUE,      -- ГАРАНТИЯ №1: один заказ на внешний ID
    status        TEXT NOT NULL DEFAULT 'NEW'
                  CHECK (status IN ('NEW','RELEASED')),
    items         JSONB NOT NULL DEFAULT '[]',
    created_at    TIMESTAMPTZ NOT NULL DEFAULT now(),
    updated_at    TIMESTAMPTZ NOT NULL DEFAULT now()
);
```

**Гарантия «один заказ на внешний ID»** — `UNIQUE(external_id)` + вставка через
`INSERT ... ON CONFLICT (external_id) DO NOTHING` (через DBAL `executeStatement`,
а не `persist/flush`, чтобы конфликт не бросал исключение, а обрабатывался явно:
`rowCount = 0` → ответ `200 existing`).
Обработка на уровне БД, а не приложения: работает при прямых вызовах API и
выживает при гонке двух запросов.

**Гарантия «два одновременных импорта → ровно один заказ»**:
- каждый HTTP-запрос обрабатывается в **своей транзакции**;
- уникальный индекс при вставке сериализует конкурентов: если оба запроса
  попали на сервер до создания записи, PostgreSQL ставит вторую вставку в
  ожидание индекса после первой — либо первая коммитится и вторая получает
  конфликт (`DO NOTHING` → `existing`), либо первая откатывается и вторая
  вставляет строку сама. **Ни при каком порядке не может получиться две строки.**
- Импорт **никогда не обновляет статус существующей строки** (`DO NOTHING`,
  а не `DO UPDATE`), поэтому не может затереть «Выдан».

**Гарантия «выдача сохраняется»** — выдача это **одна атомарная SQL-операция**
(conditional `UPDATE` + чтение в одном CTE):
```sql
WITH updated AS (
    UPDATE orders SET status = 'RELEASED', updated_at = now()
    WHERE external_id = $1 AND status = 'NEW'   -- compare-and-set
    RETURNING id, external_id, status, items, created_at, updated_at, TRUE AS first_release
)
SELECT ... FROM updated
UNION ALL
SELECT ..., FALSE FROM orders
WHERE external_id = $1 AND NOT EXISTS (SELECT 1 FROM updated)
LIMIT 1;
```
- `WHERE status = 'NEW'` — это compare-and-set: только первый запрос переводит
  строку в `RELEASED`; конкурентный запрос ждёт блокировку, видит уже `RELEASED`
  и возвращает `alreadyReleased: true`, ничего не перезаписывая;
- никакого read-modify-write на уровне приложения → нет потерянных обновлений;
- операция идемпотентна: повторная выдача возвращает тот же `order` и
  `alreadyReleased: true`;
- статус монотонный: `NEW → RELEASED`, обратных переходов нет, импорт их не создаёт;
- при одновременном импорте + выдаче: импорт вообще не пишет в `status`
  (`ON CONFLICT DO NOTHING`), поэтому итог после успешной выдачи — всегда `RELEASED`;
- после ответа клиент может перечитать состояние через `GET /api/orders/{id}`.

Конкурентность в Docker: **php-fpm** (несколько воркеров) за nginx — запросы
реально выполняются параллельно. В README — ссылка, где именно код обеспечивает
каждую гарантию (миграция, репозиторий, транзакции).

## 5. Этапы реализации и проверки (по частям)

### Этап 0 — окружение и Docker-конфиги
- PHP 8.2+ (`php8.2-cli`, `php8.2-pgsql`), PostgreSQL, Composer, `curl` — для
  проверки логики; Symfony-зависимости — через Composer.
- `build-essential`, `qt6-base-dev`, `cmake` — для сборки Qt.
- `docker/` + `docker-compose.yml` — оркестрация стека.
- Поднять PostgreSQL, создать БД, прогнать миграции.

### Этап 1 — Symfony API + тесты гарантий
Контроллеры, репозиторий, миграции, скрипты `manual-tests/reset-db.sh` и проверок.
**Проверка А (идемпотентность):** два последовательных `POST /api/import` →
`201 created`, затем `200 existing`; `GET /api/orders` → ровно 1 заказ, статус не изменился.
**Проверка Б (гонка):** `manual-tests/test-concurrent-import.sh` — два параллельных
импорта на пустую базу (`curl & curl & wait`), печатает оба ответа (ожидается
`201` + `200` в любом порядке) и итоговый `GET` → ровно один заказ.
**Проверка В (выдача):** `POST /release` дважды → одинаковый `200`, второй с
`alreadyReleased: true`; импорт во время/после выдачи не меняет статус.
PHPUnit-интеграционные тесты прогоняют все три по живому серверу.
**Проверка в Docker:** `docker compose up -d --build`
(db + php-fpm + nginx + web), затем `curl`-сценарии из
`docs/manual-testing-docker.md`.

### Этап 2 — Angular (веб-админка)
Экран один, но с двумя зонами:
- кнопка **«Загрузить заказ»** (выбор `marketplace-order.json`) → `POST /api/import`;
- **баннер результата**: «Заказ создан» / «Заказ уже был импортирован (статус: …)» / «Ошибка: …»;
- таблица заказов (внешний ID, статус по-русски, позиции);
- кнопка **«Обновить»** + фоновый polling `GET /api/orders` каждые 5 с
  (выбор способа обновления — требование задания), чтобы менеджер
  увидел выдачу, сделанную на кассе.
Раздаётся сервисом `web` (nginx): на этапе 2 его Dockerfile собирает Angular
и кладёт статику в `/usr/share/nginx/html`; `/api` он проксирует во внутренний
`nginx` → `php-fpm:9000`. В dev — `ng serve` с `proxy.conf.json` на
`http://localhost:8080` (web) либо на `php -S`.

### Этап 3 — Qt 6 / C++ (касса)
Экраны: список заказов + действие в нём.
- `QNetworkAccessManager` — **async, интерфейс не блокируется**;
- пока запрос в полёте: статус «Ожидание подтверждения…», кнопка неактивна;
- успех: статус «Выдан»;
- **потеря ответа**: соединение оборвано после коммита на сервере →
  «Результат неизвестен» + кнопка **«Сверить с сервером»** → `GET /api/orders/{id}`
  → показывает фактический статус («Выдан»);
- закрытие окна во время запроса: ответ привязан к модели заказов через
  `QPointer`/context object — если окно закрыто, результат сохраняется в модели
  и виден при следующем открытии; если приложение завершено — состояние
  восстанавливается первой загрузкой списка с сервера;
- **имитация сбоя** (для проверки №3): чекбокс «Имитировать потерю ответа»
  добавляет заголовок `X-Test-Fail: drop-response`; сервер коммитит выдачу и
  обрывает соединение, не отвечая. Повтор: включить чекбокс → «Выдать» →
  «Результат неизвестен» → «Сверить с сервером» → «Выдан».

### Этап 4 — сквозной прогон и README
1. Основной сценарий целиком через оба приложения (повторный импорт →
   один заказ, статус «Выдан», веб сообщает «уже импортирован»).
2. Фиксация проверок 2 и 3 (`manual-tests` + логи).
3. `README.md`: `docker compose up --build` + сборка Qt, шаги каждой проверки,
   где и почему обеспечиваются гарантии (см. §4), ключевые решения и
   **оставленные ограничения** (без авторизации, одиночный магазин, статусы
   только NEW/RELEASED, Qt вне Docker и т.п.).
4. Финальная вычистка репозитория, архив/тег релиза.

## 6. Сроки (3 рабочих дня)

| День | Работа |
|---|---|
| 1 | Этапы 0–1: окружение, Docker-конфиги, Symfony API, тесты гарантий → проверки А/Б/В |
| 2 | Этапы 2–3: Angular, Qt |
| 3 | Этап 4: сквозной прогон, README, финальная вычитка, релиз |

## 7. Риски и запасные варианты

- **Docker** — `docker compose config` и сборка `nginx`/`web` проходят;
  полная сборка `php-fpm` упирается в медленную загрузку базового слоя.
  Возможны мелкие правки compose после первого `docker compose up`.
- **composer/сетевые зависимости** — Symfony + Doctrine тянут пакеты при
  сборке образа; кэш volumes для composer ускоряет повторные сборки.
- **Angular + Node 24** — engines Angular CLI могут ругаться; запасной путь:
  `npm install --force` или фиксация версии CLI, совместимой с Node 24.
- **Qt в Debian 12 — Qt 6.4** — держимся API Qt 6.4 (widgets + network).
- **PostgreSQL без systemd** — запуск через `pg_ctlcluster`
  в скриптах (в Docker — обычный entrypoint образа).
- **Symfony на PHP 8.2** — Symfony 7 требует PHP ≥ 8.2, ок;
  в Docker-образе используется php:8.3-fpm.
