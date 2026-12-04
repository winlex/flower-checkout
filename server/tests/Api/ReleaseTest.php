<?php

declare(strict_types=1);

namespace App\Tests\Api;

final class ReleaseTest extends ApiTestCase
{
    public function testReleaseIsIdempotentAndSurvivesRepeatedImport(): void
    {
        $externalId = $this->uniqueExternalId('MP-RELEASE');
        $payload = $this->orderPayload($externalId);

        $import = $this->request('POST', '/api/import', $payload);
        $this->assertStatus(201, $import, 'import before release');
        $this->assertSame('NEW', $import['body']['orders'][0]['status']);

        $firstRelease = $this->request('POST', sprintf('/api/orders/%s/release', $externalId));
        $this->assertStatus(200, $firstRelease, 'first release');
        $this->assertSame('released', $firstRelease['body']['result']);
        $this->assertFalse($firstRelease['body']['alreadyReleased']);
        $this->assertSame('RELEASED', $firstRelease['body']['order']['status']);

        $secondRelease = $this->request('POST', sprintf('/api/orders/%s/release', $externalId));
        $this->assertStatus(200, $secondRelease, 'second release');
        $this->assertSame('released', $secondRelease['body']['result']);
        $this->assertTrue($secondRelease['body']['alreadyReleased']);
        $this->assertSame('RELEASED', $secondRelease['body']['order']['status']);

        $reimport = $this->request('POST', '/api/import', $payload);
        $this->assertStatus(200, $reimport, 'import after release');
        $this->assertSame([], $reimport['body']['created']);
        $this->assertSame([$externalId], $reimport['body']['existing']);
        $this->assertSame('RELEASED', $reimport['body']['orders'][0]['status']);

        $get = $this->request('GET', sprintf('/api/orders/%s', $externalId));
        $this->assertStatus(200, $get, 'get released order');
        $this->assertSame('RELEASED', $get['body']['order']['status']);
    }

    public function testReleaseUnknownOrderReturnsNotFound(): void
    {
        $externalId = $this->uniqueExternalId('MP-MISSING');

        $response = $this->request('POST', sprintf('/api/orders/%s/release', $externalId));

        $this->assertStatus(404, $response, 'release unknown order');
        $this->assertArrayHasKey('error', $response['body']);
    }

    public function testDroppedResponseStillCommitsRelease(): void
    {
        $externalId = $this->uniqueExternalId('MP-DROP');
        $payload = $this->orderPayload($externalId);

        $import = $this->request('POST', '/api/import', $payload);
        $this->assertStatus(201, $import, 'import before dropped release');

        // The hook performs the release and then truncates the response, so the
        // client must see a transport failure (or a gateway error) rather than
        // a successful release response.
        $dropped = $this->requestAllowingTransportFailure(
            'POST',
            sprintf('/api/orders/%s/release', $externalId),
            ['X-Test-Fail: drop-response'],
        );

        $this->assertTrue(
            $dropped['errno'] !== 0 || $dropped['status'] >= 500,
            'X-Test-Fail: drop-response must not return a normal response: '.$dropped['raw'],
        );

        // Although the response was lost, the transaction committed.
        $get = $this->request('GET', sprintf('/api/orders/%s', $externalId));
        $this->assertStatus(200, $get, 'get after dropped release');
        $this->assertSame('RELEASED', $get['body']['order']['status']);

        // Repeating the call is still idempotent and reports the first release.
        $repeat = $this->request('POST', sprintf('/api/orders/%s/release', $externalId));
        $this->assertStatus(200, $repeat, 'repeat release after dropped response');
        $this->assertTrue($repeat['body']['alreadyReleased']);
        $this->assertSame('RELEASED', $repeat['body']['order']['status']);
    }

    public function testConcurrentReleaseAndImportKeepReleasedStatus(): void
    {
        $externalId = $this->uniqueExternalId('MP-RELEASE-RACE');
        $payload = $this->orderPayload($externalId);

        $import = $this->request('POST', '/api/import', $payload);
        $this->assertStatus(201, $import, 'import before concurrent release');

        $responses = $this->concurrentRequests([
            ['method' => 'POST', 'path' => sprintf('/api/orders/%s/release', $externalId)],
            ['method' => 'POST', 'path' => '/api/import', 'body' => $payload],
        ]);

        $releaseResponse = null;
        $importResponse = null;
        foreach ($responses as $response) {
            if (($response['body']['result'] ?? null) === 'released') {
                $releaseResponse = $response;
            } else {
                $importResponse = $response;
            }
        }

        $this->assertNotNull($releaseResponse, 'release response must be present');
        $this->assertNotNull($importResponse, 'import response must be present');
        $this->assertStatus(200, $releaseResponse, 'concurrent release');
        $this->assertFalse($releaseResponse['body']['alreadyReleased']);
        $this->assertSame('RELEASED', $releaseResponse['body']['order']['status']);
        $this->assertStatus(200, $importResponse, 'concurrent import');
        $this->assertSame([$externalId], $importResponse['body']['existing']);

        $get = $this->request('GET', sprintf('/api/orders/%s', $externalId));
        $this->assertStatus(200, $get, 'get after concurrent release/import');
        $this->assertSame('RELEASED', $get['body']['order']['status']);
    }
}
