<?php

declare(strict_types=1);

namespace App\Tests\Api;

use PHPUnit\Framework\TestCase;

/**
 * Small live-HTTP client shared by the integration tests.
 *
 * The tests intentionally do not boot the Symfony kernel: they verify the same
 * API surface that Angular and the Qt cash desk will use.
 */
abstract class ApiTestCase extends TestCase
{
    protected string $baseUrl;

    protected function setUp(): void
    {
        $baseUrl = getenv('BASE_URL');
        if ($baseUrl === false || $baseUrl === '') {
            $baseUrl = $_ENV['BASE_URL'] ?? $_SERVER['BASE_URL'] ?? 'http://127.0.0.1:8080';
        }

        $this->baseUrl = rtrim((string) $baseUrl, '/');
    }

    /**
     * @return array{status: int, body: array<string, mixed>, raw: string}
     */
    protected function request(string $method, string $path, ?string $body = null): array
    {
        $handle = curl_init($this->baseUrl.$path);
        $this->assertNotFalse($handle);

        $headers = ['Accept: application/json'];
        if ($body !== null) {
            $headers[] = 'Content-Type: application/json';
        }

        curl_setopt_array($handle, [
            CURLOPT_RETURNTRANSFER => true,
            CURLOPT_CUSTOMREQUEST => $method,
            CURLOPT_HTTPHEADER => $headers,
            CURLOPT_CONNECTTIMEOUT => 5,
            CURLOPT_TIMEOUT => 10,
        ]);

        if ($body !== null) {
            curl_setopt($handle, CURLOPT_POSTFIELDS, $body);
        }

        $raw = curl_exec($handle);
        if ($raw === false) {
            $error = curl_error($handle);
            curl_close($handle);
            $this->fail(sprintf('HTTP %s %s failed: %s', $method, $path, $error));
        }

        $status = (int) curl_getinfo($handle, CURLINFO_RESPONSE_CODE);
        curl_close($handle);

        return [
            'status' => $status,
            'body' => $this->decode($raw),
            'raw' => $raw,
        ];
    }

    /**
     * Like request(), but tolerates a response whose connection dies mid-body.
     *
     * @param list<string> $headers
     *
     * @return array{status: int, raw: string, errno: int, error: string}
     */
    protected function requestAllowingTransportFailure(
        string $method,
        string $path,
        array $headers = [],
        ?string $body = null,
    ): array {
        $handle = curl_init($this->baseUrl.$path);
        $this->assertNotFalse($handle);

        $httpHeaders = array_merge(['Accept: application/json'], $headers);
        if ($body !== null) {
            $httpHeaders[] = 'Content-Type: application/json';
        }

        curl_setopt_array($handle, [
            CURLOPT_RETURNTRANSFER => true,
            CURLOPT_CUSTOMREQUEST => $method,
            CURLOPT_HTTPHEADER => $httpHeaders,
            CURLOPT_CONNECTTIMEOUT => 5,
            CURLOPT_TIMEOUT => 10,
        ]);

        if ($body !== null) {
            curl_setopt($handle, CURLOPT_POSTFIELDS, $body);
        }

        $raw = curl_exec($handle);
        $errno = curl_errno($handle);
        $error = curl_error($handle);
        $status = (int) curl_getinfo($handle, CURLINFO_RESPONSE_CODE);
        curl_close($handle);

        return [
            'status' => $status,
            'raw' => false === $raw ? '' : $raw,
            'errno' => $errno,
            'error' => $error,
        ];
    }

    /**
     * Fires the same POST twice at the same time.
     *
     * @return list<array{status: int, body: array<string, mixed>, raw: string}>
     */
    protected function concurrentImports(string $payload): array
    {
        return $this->concurrentRequests([
            ['method' => 'POST', 'path' => '/api/import', 'body' => $payload],
            ['method' => 'POST', 'path' => '/api/import', 'body' => $payload],
        ]);
    }

    /**
     * @param list<array{method: string, path: string, body?: string|null}> $requests
     *
     * @return list<array{status: int, body: array<string, mixed>, raw: string}>
     */
    protected function concurrentRequests(array $requests): array
    {
        $multi = curl_multi_init();
        $handles = [];

        foreach ($requests as $request) {
            $handle = curl_init($this->baseUrl.$request['path']);
            $this->assertNotFalse($handle);

            $headers = ['Accept: application/json'];
            if (($request['body'] ?? null) !== null) {
                $headers[] = 'Content-Type: application/json';
            }

            curl_setopt_array($handle, [
                CURLOPT_RETURNTRANSFER => true,
                CURLOPT_CUSTOMREQUEST => $request['method'],
                CURLOPT_HTTPHEADER => $headers,
                CURLOPT_CONNECTTIMEOUT => 5,
                CURLOPT_TIMEOUT => 10,
            ]);

            if (($request['body'] ?? null) !== null) {
                curl_setopt($handle, CURLOPT_POSTFIELDS, $request['body']);
            }

            curl_multi_add_handle($multi, $handle);
            $handles[] = $handle;
        }

        do {
            $multiStatus = curl_multi_exec($multi, $active);
            if ($active) {
                curl_multi_select($multi, 1.0);
            }
        } while ($active && $multiStatus === CURLM_OK);

        $results = [];
        foreach ($handles as $handle) {
            $raw = curl_multi_getcontent($handle);
            if ($raw === false || $raw === null) {
                $this->fail('Concurrent request returned no content.');
            }

            $results[] = [
                'status' => (int) curl_getinfo($handle, CURLINFO_RESPONSE_CODE),
                'body' => $this->decode($raw),
                'raw' => $raw,
            ];

            curl_multi_remove_handle($multi, $handle);
            curl_close($handle);
        }

        curl_multi_close($multi);

        return $results;
    }

    protected function orderPayload(string $externalId): string
    {
        return json_encode([
            'orders' => [
                [
                    'id' => $externalId,
                    'status' => 'NEW',
                    'items' => [
                        [
                            'sku' => 'SKU-TEST',
                            'name' => 'Test item',
                            'qty' => 1,
                        ],
                    ],
                ],
            ],
        ], JSON_THROW_ON_ERROR | JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES);
    }

    protected function uniqueExternalId(string $prefix = 'MP-TEST'): string
    {
        return sprintf('%s-%s', $prefix, bin2hex(random_bytes(6)));
    }

    /**
     * @param array{status: int, body: array<string, mixed>, raw: string} $response
     */
    protected function assertStatus(int $expected, array $response, string $context = ''): void
    {
        $this->assertSame(
            $expected,
            $response['status'],
            trim($context."\n".$response['raw']),
        );
    }

    /**
     * @return array<string, mixed>
     */
    private function decode(string $raw): array
    {
        try {
            $decoded = json_decode($raw, true, 512, JSON_THROW_ON_ERROR);
        } catch (\JsonException $exception) {
            $this->fail(sprintf('Response is not valid JSON (%s): %s', $exception->getMessage(), $raw));
        }

        $this->assertIsArray($decoded, 'Response must be a JSON object or array: '.$raw);

        return $decoded;
    }
}
