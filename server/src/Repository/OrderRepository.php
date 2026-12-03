<?php

declare(strict_types=1);

namespace App\Repository;

use Doctrine\DBAL\ArrayParameterType;
use Doctrine\DBAL\Connection;
use Doctrine\DBAL\ParameterType;

/**
 * All order persistence lives here so the HTTP layer cannot accidentally
 * introduce a read-modify-write sequence around the status column.
 */
final class OrderRepository
{
    private const ORDER_COLUMNS = 'id, external_id, status, items, created_at, updated_at';

    public function __construct(private readonly Connection $connection)
    {
    }

    /**
     * Imports orders without ever touching an already existing row.
     *
     * The unique index on external_id serializes concurrent inserts:
     * - the first insert creates the row and returns 1 affected row;
     * - the second insert waits for the first transaction, then hits
     *   ON CONFLICT DO NOTHING and returns 0 affected rows.
     *
     * @param list<array{externalId: string, items: array<array-key, mixed>}> $orders
     *
     * @return array{created: list<string>, existing: list<string>, orders: list<array<string, mixed>>}
     */
    public function import(array $orders): array
    {
        return $this->connection->transactional(function () use ($orders): array {
            $created = [];
            $existing = [];

            foreach ($orders as $order) {
                $affectedRows = (int) $this->connection->executeStatement(
                    <<<'SQL'
                        INSERT INTO orders (external_id, items)
                        VALUES (:external_id, CAST(:items AS jsonb))
                        ON CONFLICT (external_id) DO NOTHING
                        SQL,
                    [
                        'external_id' => $order['externalId'],
                        'items' => $this->encodeItems($order['items']),
                    ],
                    [
                        'items' => ParameterType::STRING,
                    ],
                );

                if ($affectedRows === 1) {
                    $created[] = $order['externalId'];
                } else {
                    $existing[] = $order['externalId'];
                }
            }

            return [
                'created' => $created,
                'existing' => $existing,
                'orders' => $this->findByExternalIds(array_column($orders, 'externalId')),
            ];
        });
    }

    /**
     * @return list<array<string, mixed>>
     */
    public function findAll(): array
    {
        $rows = $this->connection->executeQuery(
            'SELECT '.self::ORDER_COLUMNS.' FROM orders ORDER BY id ASC',
        )->fetchAllAssociative();

        return array_map($this->mapOrder(...), $rows);
    }

    /**
     * @return array<string, mixed>|null
     */
    public function findByExternalId(string $externalId): ?array
    {
        $row = $this->connection->executeQuery(
            'SELECT '.self::ORDER_COLUMNS.' FROM orders WHERE external_id = :external_id',
            ['external_id' => $externalId],
        )->fetchAssociative();

        return $row === false ? null : $this->mapOrder($row);
    }

    /**
     * Atomically releases an order and reports whether this call changed it.
     *
     * The UPDATE is the only write. Its WHERE clause makes the operation a
     * compare-and-set: concurrent releases cannot both report the first
     * transition, and the second one simply observes the already released row.
     * The whole operation is a single statement, so a concurrent import cannot
     * slip between the write and the read.
     *
     * @return array{order: array<string, mixed>, alreadyReleased: bool}|null
     */
    public function release(string $externalId): ?array
    {
        $row = $this->connection->executeQuery(
            <<<'SQL'
                WITH updated AS (
                    UPDATE orders
                    SET status = 'RELEASED', updated_at = now()
                    WHERE external_id = :external_id_update
                      AND status = 'NEW'
                    RETURNING id, external_id, status, items, created_at, updated_at, TRUE AS first_release
                )
                SELECT id, external_id, status, items, created_at, updated_at, first_release
                FROM updated
                UNION ALL
                SELECT id, external_id, status, items, created_at, updated_at, FALSE AS first_release
                FROM orders
                WHERE external_id = :external_id_select
                  AND NOT EXISTS (SELECT 1 FROM updated)
                LIMIT 1
                SQL,
            [
                'external_id_update' => $externalId,
                'external_id_select' => $externalId,
            ],
        )->fetchAssociative();

        if ($row === false) {
            return null;
        }

        $firstRelease = filter_var($row['first_release'], FILTER_VALIDATE_BOOLEAN);
        unset($row['first_release']);

        return [
            'order' => $this->mapOrder($row),
            'alreadyReleased' => !$firstRelease,
        ];
    }

    /**
     * @param list<string> $externalIds
     *
     * @return list<array<string, mixed>>
     */
    private function findByExternalIds(array $externalIds): array
    {
        $externalIds = array_values(array_unique($externalIds));
        if ($externalIds === []) {
            return [];
        }

        $rows = $this->connection->executeQuery(
            'SELECT '.self::ORDER_COLUMNS.' FROM orders WHERE external_id IN (:external_ids) ORDER BY id ASC',
            ['external_ids' => $externalIds],
            ['external_ids' => ArrayParameterType::STRING],
        )->fetchAllAssociative();

        $byExternalId = [];
        foreach ($rows as $row) {
            $order = $this->mapOrder($row);
            $byExternalId[$order['externalId']] = $order;
        }

        $result = [];
        foreach ($externalIds as $externalId) {
            if (isset($byExternalId[$externalId])) {
                $result[] = $byExternalId[$externalId];
            }
        }

        return $result;
    }

    /**
     * @param array<array-key, mixed> $items
     */
    private function encodeItems(array $items): string
    {
        return json_encode($items, JSON_THROW_ON_ERROR | JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES);
    }

    /**
     * @param array<string, mixed> $row
     *
     * @return array<string, mixed>
     */
    private function mapOrder(array $row): array
    {
        $items = $row['items'];
        if (!is_array($items)) {
            $decoded = json_decode((string) $items, true);
            $items = is_array($decoded) ? $decoded : [];
        }

        return [
            'id' => (int) $row['id'],
            'externalId' => (string) $row['external_id'],
            'status' => (string) $row['status'],
            'items' => $items,
            'createdAt' => $this->formatTimestamp($row['created_at']),
            'updatedAt' => $this->formatTimestamp($row['updated_at']),
        ];
    }

    private function formatTimestamp(mixed $value): string
    {
        if ($value instanceof \DateTimeInterface) {
            return $value->format(\DateTimeInterface::ATOM);
        }

        try {
            return (new \DateTimeImmutable((string) $value))->format(\DateTimeInterface::ATOM);
        } catch (\Exception) {
            return (string) $value;
        }
    }
}
