<?php

declare(strict_types=1);

namespace App\Controller;

use App\Repository\OrderRepository;
use Symfony\Component\HttpFoundation\JsonResponse;
use Symfony\Component\HttpFoundation\Request;
use Symfony\Component\HttpFoundation\Response;
use Symfony\Component\Routing\Attribute\Route;

#[Route('/api/orders', name: 'api_orders_')]
final class OrderController
{
    public function __construct(private readonly OrderRepository $orders)
    {
    }

    #[Route('', name: 'list', methods: ['GET'])]
    public function index(): JsonResponse
    {
        return new JsonResponse(['orders' => $this->orders->findAll()]);
    }

    #[Route('/{id}', name: 'show', methods: ['GET'])]
    public function show(string $id): JsonResponse
    {
        $order = $this->orders->findByExternalId($id);
        if ($order === null) {
            return new JsonResponse(['error' => 'Order not found.'], JsonResponse::HTTP_NOT_FOUND);
        }

        return new JsonResponse(['order' => $order]);
    }

    #[Route('/{id}/release', name: 'release', methods: ['POST'])]
    public function release(string $id, Request $request): Response
    {
        $result = $this->orders->release($id);
        if ($result === null) {
            return new JsonResponse(['error' => 'Order not found.'], JsonResponse::HTTP_NOT_FOUND);
        }

        $payload = [
            'result' => 'released',
            'alreadyReleased' => $result['alreadyReleased'],
            'order' => $result['order'],
        ];

        // Test-only hook used by the Qt cash desk to exercise the "response lost
        // after commit" scenario. The release above is already committed; the
        // response declares a larger body than it sends, so the client sees a
        // transport/protocol failure instead of a successful release.
        if ('drop-response' === $request->headers->get('X-Test-Fail')) {
            return $this->droppedResponse($payload);
        }

        return new JsonResponse($payload);
    }

    /**
     * @param array<string, mixed> $payload
     */
    private function droppedResponse(array $payload): Response
    {
        // Send a valid-looking JSON prefix and promise more bytes than follow.
        // `X-Accel-Buffering: no` makes nginx forward the headers immediately,
        // so the downstream client observes the connection closing mid-body.
        return new Response(
            substr(json_encode($payload, JSON_THROW_ON_ERROR), 0, 16),
            Response::HTTP_OK,
            [
                'Content-Type' => 'application/json',
                'Content-Length' => '4096',
                'X-Accel-Buffering' => 'no',
                'Connection' => 'close',
            ],
        );
    }
}
