<?php

declare(strict_types=1);

namespace App\Tests\Api;

final class ConcurrentImportTest extends ApiTestCase
{
    public function testTwoConcurrentImportsCreateExactlyOneOrder(): void
    {
        $externalId = $this->uniqueExternalId('MP-RACE');
        $payload = $this->orderPayload($externalId);

        $responses = $this->concurrentImports($payload);

        $statuses = array_map(static fn (array $response): int => $response['status'], $responses);
        sort($statuses);
        $this->assertSame([200, 201], $statuses, 'exactly one request must create the order');

        $createdResponses = 0;
        $existingResponses = 0;
        foreach ($responses as $response) {
            if (($response['body']['created'] ?? []) === [$externalId]) {
                ++$createdResponses;
            }
            if (($response['body']['existing'] ?? []) === [$externalId]) {
                ++$existingResponses;
            }
        }

        $this->assertSame(1, $createdResponses, 'one response reports created');
        $this->assertSame(1, $existingResponses, 'one response reports existing');

        $list = $this->request('GET', '/api/orders');
        $this->assertStatus(200, $list, 'orders list');

        $matching = array_values(array_filter(
            $list['body']['orders'],
            static fn (array $order): bool => $order['externalId'] === $externalId,
        ));

        $this->assertCount(1, $matching, 'the race must produce exactly one row');
        $this->assertSame('NEW', $matching[0]['status']);
    }
}
