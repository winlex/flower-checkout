# flower-checkout web

Angular-админка магазина: импорт заказа с маркетплейса и таблица заказов с
автообновлением каждые 5 секунд. API — Symfony, контракт описан в корневом
`PLAN.md`; в production статику раздаёт nginx-сервис `web`.

## Разработка

Бэкенд должен быть доступен на `http://127.0.0.1:8080` (Docker Compose или
`php -S`), потому что `ng serve` проксирует `/api` туда (см. `proxy.conf.json`).

```bash
npm install
npm start
```

Приложение откроется на `http://localhost:4200`.

## Сборка

```bash
npm run build
```

Результат — `dist/web/browser`; именно эту папку копирует `docker/web/Dockerfile`.

## Тесты

```bash
npm test -- --watch=false
```

Юнит-тесты (Vitest + jsdom) проверяют загрузку списка, импорт файла, баннеры
успеха/ошибки и отображение статусов.
