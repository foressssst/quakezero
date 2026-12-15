<?php

declare(strict_types=1);

if (PHP_SAPI !== 'cli') {
    http_response_code(404);
    exit;
}

require __DIR__ . '/matchmaking.php';

$db = database();
$db->beginTransaction();
try {
    lockQueue($db);
    expireQueuedTickets($db, time());
    $db->commit();
} catch (Throwable $error) {
    $db->rollBack();
    throw $error;
}
