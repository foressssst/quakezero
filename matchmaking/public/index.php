<?php

declare(strict_types=1);

require dirname(__DIR__) . '/matchmaking.php';

header('Content-Type: application/json; charset=utf-8');
header('Cache-Control: no-store');

try {
    if (($_SERVER['REQUEST_METHOD'] ?? '') !== 'POST') {
        header('Allow: POST');
        throw new RequestError('method_not_allowed', 405);
    }
    $body = file_get_contents('php://input', false, null, 0, MAX_BODY + 1);
    if ($body === false || strlen($body) > MAX_BODY) {
        throw new RequestError('request_too_large', 413);
    }
    try {
        $request = json_decode($body, true, 16, JSON_THROW_ON_ERROR);
    } catch (JsonException $error) {
        throw new RequestError('invalid_json', 400, $error);
    }
    echo json_encode(handleRequest($request), JSON_THROW_ON_ERROR);
} catch (RequestError $error) {
    http_response_code($error->getCode());
    echo json_encode(['status' => $error->getMessage()]);
} catch (Throwable $error) {
    $status = 'unavailable';
    if ($error instanceof PDOException) {
        $status = 'database_unavailable';
    } elseif ($error instanceof RatingSourceError) {
        $status = 'rating_unavailable';
    }
    error_log("Matchmaking [$status]: " . $error->getMessage());
    http_response_code(503);
    echo json_encode(['status' => $status]);
}
