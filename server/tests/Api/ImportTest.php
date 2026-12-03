<?php

declare(strict_types=1);

namespace App\Tests\Api;

final class ImportTest extends ApiTestCase
{
    public function testSequentialImportIsIdempotent(): void
    {
        $externalId = $this->uniqueExternalId();
        $payload = $this->orderPayload($externalId);

        $first = $this->request('POST', '/api/import', $payload);
        $this->assertStatus(201, $first, 'first import');
        $this->assertSame([$externalId], $first['body']['created']);
        $this->assertSame([], $first['body']['existing']);
        $this->assertCount(1, $first['body']['orders']);
        $this->assertSame($externalId, $first['body']['orders'][0]['externalId']);
        $this->assertSame('NEW', $first['body']['orders'][0]['status']);
        $items = $first['body']['orders'][0]['items'];
        $this->assertCount(1, $items);
        $this->assertSame('SKU-TEST', $items[0]['sku']);
        $this->assertSame('Test item', $items[0]['name']);
        $this->assertSame(1, $items[0]['qty']);

        $second = $this->request('POST', '/api/import', $payload);
        $this->assertStatus(200, $second, 'second import');
        $this->assertSame([], $second['body']['created']);
        $this->assertSame([$externalId], $second['body']['existing']);
        $this->assertCount(1, $second['body']['orders']);
        $this->assertSame('NEW', $second['body']['orders'][0]['status']);

        $list = $this->request('GET', '/api/orders');
        $this->assertStatus(200, $list, 'orders list');

        $matching = array_values(array_filter(
            $list['body']['orders'],
            static fn (array $order): bool => $order['externalId'] === $externalId,
        ));

        $this->assertCount(1, $matching);
        $this->assertSame('NEW', $matching[0]['status']);
    }

    public function testInvalidJsonReturnsBadRequest(): void
    {
        $response = $this->request('POST', '/api/import', '{"orders":');

        $this->assertStatus(400, $response, 'invalid JSON');
        $this->assertArrayHasKey('error', $response['body']);
    }

    public function testMissingExternalIdReturnsBadRequest(): void
    {
        $payload = json_encode(['orders' => [['items' => []]]], JSON_THROW_ON_ERROR);

        $response = $this->request('POST', '/api/import', $payload);

        $this->assertStatus(400, $response, 'missing external id');
        $this->assertArrayHasKey('error', $response['body']);
    }

    public function testMultipleOrdersInOnePayload(): void
    {
        $firstId = $this->uniqueExternalId('MP-MULTI-A');
        $secondId = $this->uniqueExternalId('MP-MULTI-B');
        $payload = json_encode([
            'orders' => [
                ['id' => $firstId, 'items' => [['sku' => 'A', 'name' => 'A', 'qty' => 1]]],
                ['id' => $secondId, 'items' => [['sku' => 'B', 'name' => 'B', 'qty' => 2]]],
            ],
        ], JSON_THROW_ON_ERROR);

        $response = $this->request('POST', '/api/import', $payload);

        $this->assertStatus(201, $response, 'multiple orders');
        $this->assertSame([$firstId, $secondId], $response['body']['created']);
        $this->assertSame([], $response['body']['existing']);
        $this->assertCount(2, $response['body']['orders']);
    }
}
