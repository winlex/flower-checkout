<?php

declare(strict_types=1);

namespace App\Controller;

use App\Repository\OrderRepository;
use Symfony\Component\HttpFoundation\JsonResponse;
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
    public function release(string $id): JsonResponse
    {
        $result = $this->orders->release($id);
        if ($result === null) {
            return new JsonResponse(['error' => 'Order not found.'], JsonResponse::HTTP_NOT_FOUND);
        }

        return new JsonResponse([
            'result' => 'released',
            'alreadyReleased' => $result['alreadyReleased'],
            'order' => $result['order'],
        ]);
    }
}
