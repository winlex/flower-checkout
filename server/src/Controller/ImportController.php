<?php

declare(strict_types=1);

namespace App\Controller;

use App\Exception\InvalidOrderPayload;
use App\Repository\OrderRepository;
use App\Service\OrderPayloadNormalizer;
use Symfony\Component\HttpFoundation\JsonResponse;
use Symfony\Component\HttpFoundation\Request;
use Symfony\Component\Routing\Attribute\Route;

final class ImportController
{
    public function __construct(
        private readonly OrderPayloadNormalizer $normalizer,
        private readonly OrderRepository $orders,
    ) {
    }

    #[Route('/api/import', name: 'api_import', methods: ['POST'])]
    public function __invoke(Request $request): JsonResponse
    {
        try {
            $normalizedOrders = $this->normalizer->normalize($request->getContent());
        } catch (InvalidOrderPayload $exception) {
            return new JsonResponse(['error' => $exception->getMessage()], JsonResponse::HTTP_BAD_REQUEST);
        }

        $result = $this->orders->import($normalizedOrders);
        $status = $result['created'] === []
            ? JsonResponse::HTTP_OK
            : JsonResponse::HTTP_CREATED;

        return new JsonResponse($result, $status);
    }
}
