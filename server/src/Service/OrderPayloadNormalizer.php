<?php

declare(strict_types=1);

namespace App\Service;

use App\Exception\InvalidOrderPayload;

/**
 * Normalizes the marketplace payload into a list of orders.
 *
 * The exact marketplace file is an external contract, so the parser accepts the
 * common id/items field names instead of being tied to one spelling. Everything
 * else in the payload is intentionally ignored: only the external id and the
 * items are part of this task's schema.
 */
final class OrderPayloadNormalizer
{
    private const EXTERNAL_ID_KEYS = [
        'external_id',
        'externalId',
        'order_id',
        'orderId',
        'order_number',
        'orderNumber',
        'number',
        'id',
    ];

    private const ITEM_KEYS = [
        'items',
        'order_items',
        'orderItems',
        'lines',
        'products',
    ];

    /**
     * @return list<array{externalId: string, items: array<array-key, mixed>}>
     *
     * @throws InvalidOrderPayload
     */
    public function normalize(string $content): array
    {
        try {
            $payload = json_decode($content, true, 512, JSON_THROW_ON_ERROR);
        } catch (\JsonException $exception) {
            throw new InvalidOrderPayload('Invalid JSON: '.$exception->getMessage(), 0, $exception);
        }

        if (!is_array($payload)) {
            throw new InvalidOrderPayload('The request body must be a JSON object or an array of orders.');
        }

        $candidates = $this->extractCandidates($payload);
        if ($candidates === []) {
            throw new InvalidOrderPayload('No orders found in the payload.');
        }

        $normalized = [];
        foreach ($candidates as $index => $candidate) {
            if (!is_array($candidate)) {
                throw new InvalidOrderPayload(sprintf('Order #%d must be a JSON object.', $index));
            }

            $externalId = $this->extractExternalId($candidate);
            if ($externalId === null) {
                throw new InvalidOrderPayload(sprintf(
                    'Order #%d has no external id (expected one of: %s).',
                    $index,
                    implode(', ', self::EXTERNAL_ID_KEYS),
                ));
            }

            // A duplicate id inside one request is not an error: the database
            // unique constraint decides which one is the first insert.
            $normalized[$externalId] ??= [
                'externalId' => $externalId,
                'items' => $this->extractItems($candidate, $externalId),
            ];
        }

        return array_values($normalized);
    }

    /**
     * @param array<array-key, mixed> $payload
     *
     * @return list<mixed>
     */
    private function extractCandidates(array $payload): array
    {
        if (array_is_list($payload)) {
            return $payload;
        }

        if (isset($payload['orders']) && is_array($payload['orders'])) {
            return array_is_list($payload['orders']) ? $payload['orders'] : [$payload['orders']];
        }

        if (isset($payload['order']) && is_array($payload['order'])) {
            return [$payload['order']];
        }

        return [$payload];
    }

    /**
     * @param array<array-key, mixed> $order
     */
    private function extractExternalId(array $order): ?string
    {
        foreach (self::EXTERNAL_ID_KEYS as $key) {
            if (!array_key_exists($key, $order)) {
                continue;
            }

            $value = $order[$key];
            if (!is_string($value) && !is_int($value)) {
                continue;
            }

            $externalId = trim((string) $value);
            if ($externalId !== '') {
                return $externalId;
            }
        }

        return null;
    }

    /**
     * @param array<array-key, mixed> $order
     *
     * @return array<array-key, mixed>
     */
    private function extractItems(array $order, string $externalId): array
    {
        foreach (self::ITEM_KEYS as $key) {
            if (!array_key_exists($key, $order)) {
                continue;
            }

            $items = $order[$key];
            if (!is_array($items)) {
                throw new InvalidOrderPayload(sprintf(
                    'Order "%s": field "%s" must be an array.',
                    $externalId,
                    $key,
                ));
            }

            return $items;
        }

        return [];
    }
}
