<?php

declare(strict_types=1);

const MAX_BODY = 300000;
const MAX_SERVERS = 4096;
const MAX_PING = 50;
const MAX_ELO_DIFF = 150;
const RELAX_MATCH_AFTER = 7 * 60;
const RELAXED_PING_DIFF = 30;
const DEFAULT_OPPONENT_ELO = 1500;
const DEFAULT_PING_DIFF = 15;
const QUEUE_LEASE = 45;
const MATCH_LEASE = 30;
const LIVE_INTERVAL = 10;
const LIVE_MAX_AGE = 20;
const SERVER_CHECKS_PER_REQUEST = 2;
const SERVER_CHECK_TIMEOUT_MS = 1200;
const SERVER_CHECK_RETRY = 10;
const QLSTATS = 'https://qlstats.net';

final class RequestError extends RuntimeException
{
}

final class RatingSourceError extends RuntimeException
{
}

function database(): PDO
{
    return new PDO(
        getenv('MM_DB_DSN') ?: 'mysql:host=127.0.0.1;dbname=matchmaking;charset=utf8mb4',
        getenv('MM_DB_USER') ?: 'matchmaking',
        getenv('MM_DB_PASSWORD') ?: '',
        [PDO::ATTR_ERRMODE => PDO::ERRMODE_EXCEPTION, PDO::ATTR_EMULATE_PREPARES => false]
    );
}

function isSteamId($id): bool
{
    return is_string($id) && preg_match('/^[0-9]{17}$/D', $id) === 1;
}

function isAddress($address): bool
{
    if (!is_string($address) || !preg_match('/^([0-9.]+):([1-9][0-9]{0,4})$/D', $address, $parts)) {
        return false;
    }
    return filter_var($parts[1], FILTER_VALIDATE_IP, FILTER_FLAG_IPV4) !== false && (int) $parts[2] <= 65535;
}

function readServerList($entries): array
{
    if (!is_array($entries) || !$entries || count($entries) > MAX_SERVERS || array_values($entries) !== $entries) {
        throw new RequestError('invalid_servers', 400);
    }

    $servers = [];
    foreach ($entries as $entry) {
        $address = $entry['address'] ?? null;
        $ping = $entry['ping'] ?? null;
        $empty = $entry['empty'] ?? null;
        if (!isAddress($address) || !is_int($ping) || $ping < 1 || $ping > MAX_PING || !is_bool($empty)) {
            throw new RequestError('invalid_server', 400);
        }
        if ($empty) {
            $servers[$address] = ['ping' => $ping, 'empty' => true];
        }
    }
    return $servers;
}

function qlstats(string $path, int $timeout = 3500): array
{
    if (!function_exists('curl_init')) {
        throw new RatingSourceError('The PHP curl extension is unavailable');
    }
    $curl = curl_init(QLSTATS . $path);
    curl_setopt_array($curl, [
        CURLOPT_RETURNTRANSFER => true,
        CURLOPT_CONNECTTIMEOUT_MS => min(1800, $timeout),
        CURLOPT_TIMEOUT_MS => $timeout,
        CURLOPT_USERAGENT => 'QuakeZero-Matchmaking/1',
        CURLOPT_HTTPHEADER => ['Accept: application/json'],
    ]);
    $body = curl_exec($curl);
    $code = curl_getinfo($curl, CURLINFO_RESPONSE_CODE);
    if (!is_string($body) || $code !== 200) {
        $detail = curl_error($curl);
        throw new RatingSourceError("QLStats request failed (HTTP $code) $detail");
    }

    $data = json_decode($body, true, 32, JSON_BIGINT_AS_STRING);
    if (!is_array($data)) {
        throw new RatingSourceError('Invalid QLStats response');
    }
    return $data;
}

function rosterAllowsMatch(array $data, ?string $expected): bool
{
    $players = $data['players'] ?? null;
    $info = $data['serverinfo'] ?? null;
    $playing = $expected === null ? 0 : 1;
    if (($data['ok'] ?? false) !== true || !is_array($players) || count($players) !== $playing ||
        !is_array($info) || ($info['gt'] ?? 'duel') !== 'duel' || (int) ($info['pc'] ?? $playing) !== $playing ||
        (int) ($info['sc'] ?? 0) !== 0 || (int) ($info['bc'] ?? 0) !== 0) {
        return false;
    }
    return $expected === null || (($players[0]['steamid'] ?? null) === $expected && ($players[0]['team'] ?? null) === 0);
}

function verifyMatchServer(array $verification): bool
{
    if (!isAddress($verification['address'])) {
        return false;
    }
    try {
        $data = qlstats('/api/server/' . $verification['address'] . '/players', SERVER_CHECK_TIMEOUT_MS);
        return rosterAllowsMatch($data, $verification['steamid']);
    } catch (RatingSourceError $error) {
        error_log('Matchmaking [server_players]: ' . $error->getMessage());
        return false;
    }
}

function duelElo(string $steamid): ?int
{
    $data = qlstats('/elo/' . $steamid);
    if (!is_array($data['players'] ?? null)) {
        throw new RatingSourceError('Invalid QLStats ELO response');
    }
    foreach ($data['players'] as $player) {
        $elo = $player['duel']['elo'] ?? null;
        if ((string) ($player['steamid'] ?? '') === $steamid && is_int($elo) && $elo > 0 && $elo <= 65535) {
            return $elo;
        }
    }
    return null;
}

function refreshLiveGames(PDO $db): void
{
    $now = time();
    $claim = $db->prepare('UPDATE matchmaking_state SET live_next_fetch = ? WHERE id = 1 AND live_next_fetch <= ?');
    $claim->execute([$now + LIVE_INTERVAL, $now]);
    if ($claim->rowCount() === 0) {
        return;
    }

    try {
        $data = qlstats('/api/nowplaying?gt=duel&limit=100');
        $games = $data['duel'] ?? [];
        if (!is_array($games) || array_values($games) !== $games) {
            throw new RuntimeException('Invalid QLStats nowplaying response');
        }
        $save = $db->prepare('UPDATE matchmaking_state SET live_games = ?, live_fetched_at = ? WHERE id = 1');
        $save->execute([json_encode($games, JSON_THROW_ON_ERROR), time()]);
    } catch (RuntimeException $error) {
        error_log('Matchmaking: ' . $error->getMessage());
    }
}

function liveOpponent(array $player, array $live, array $reserved, bool $relaxed): ?array
{
    $servers = $player['servers'];
    $match = null;
    $score = null;
    foreach ($live as $game) {
        $server = $game['server'] ?? null;
        $steamid = $game['steamid'] ?? null;
        if (!isAddress($server) || !isSteamId($steamid) || $steamid === $player['steamid'] ||
            isset($game['opponent']) || !isset($servers[$server]) || isset($reserved[$server])) {
            continue;
        }
        $rating = filter_var($game['rating'] ?? null, FILTER_VALIDATE_INT, ['options' => ['min_range' => 1, 'max_range' => 65535]]);
        $rating = $rating === false ? DEFAULT_OPPONENT_ELO : $rating;
        $difference = abs($player['elo'] - $rating);
        $candidate = [$difference, $servers[$server]['ping'], $server];
        if (($relaxed || $difference <= MAX_ELO_DIFF) && ($score === null || $candidate < $score)) {
            $score = $candidate;
            $match = ['address' => $server, 'steamid' => $steamid, 'elo' => $rating];
        }
    }
    return $match;
}

function queueOpponent(array $player, iterable $queue, array $occupied, int $maxPingDiff, int $now, int $relaxBefore): ?array
{
    $match = null;
    $score = null;
    foreach ($queue as $other) {
        $pingLimit = min($player['created_at'], $other['created_at']) <= $relaxBefore ? RELAXED_PING_DIFF : $maxPingDiff;
        $otherServers = eligibleServers(json_decode($other['servers'], true, 16, JSON_THROW_ON_ERROR), $now);
        foreach (array_intersect_key($player['servers'], $otherServers) as $address => $server) {
            if (isset($occupied[$address])) {
                continue;
            }
            $ping = $server['ping'];
            $otherPing = $otherServers[$address]['ping'];
            $pingDiff = abs($ping - $otherPing);
            if ($pingDiff > $pingLimit) {
                continue;
            }
            $candidate = [
                $pingDiff,
                max($ping, $otherPing),
                abs($player['elo'] - $other['elo']),
                $other['created_at'],
                $address,
            ];
            if ($score === null || $candidate < $score) {
                $score = $candidate;
                $match = ['token' => $other['token'], 'address' => $address,
                          'steamid' => $other['steamid'], 'elo' => $other['elo']];
            }
        }
    }
    return $match;
}

function eligibleServers(array $servers, int $now): array
{
    return array_filter($servers, function (array $server) use ($now): bool {
        return $server['empty'] && ($server['retry_after'] ?? 0) <= $now;
    });
}

function ticket(PDO $db, string $token): ?array
{
    $query = $db->prepare('SELECT * FROM matchmaking_queue WHERE token = ?');
    $query->execute([$token]);
    return $query->fetch(PDO::FETCH_ASSOC) ?: null;
}

function assignMatch(PDO $db, string $token, array $player, array $opponent): array
{
    $address = $opponent['address'];
    $expires = time() + MATCH_LEASE;
    $save = $db->prepare("UPDATE matchmaking_queue SET status = 'matched', match_address = ?, expires_at = ?,
                          opponent_steamid = ?, opponent_elo = ? WHERE token = ?");
    $save->execute([$address, $expires, $opponent['steamid'], $opponent['elo'], $token]);
    if (isset($opponent['token'])) {
        $save->execute([$address, $expires, $player['steamid'], $player['elo'], $opponent['token']]);
    }
    return ['status' => 'matched', 'address' => $address];
}

function lockQueue(PDO $db): array
{
    // Serialise expiry, discovery and assignment so concurrent joins cannot claim the same player or server.
    $state = $db->query('SELECT * FROM matchmaking_state WHERE id = 1 FOR UPDATE')->fetch(PDO::FETCH_ASSOC);
    if (!$state) {
        throw new RuntimeException('Matchmaking schema is missing the state row');
    }
    return $state;
}

function expireQueuedTickets(PDO $db, int $now): void
{
    $expire = $db->prepare("UPDATE matchmaking_queue SET status = 'expired' WHERE status = 'queued' AND expires_at <= ?");
    $expire->execute([$now]);
}

function updateQueue(PDO $db, string $action, string $token, ?array $join, array $rejected, ?array $verified,
                     ?string $cancelSteamId = null): array
{
    $state = lockQueue($db);
    $now = time();
    expireQueuedTickets($db, $now);
    if ($action === 'cancel') {
        $cancel = $db->prepare("UPDATE matchmaking_queue SET status = 'cancelled', expires_at = ?
                                 WHERE token = ? AND status IN ('queued', 'matched') AND expires_at > ?");
        $cancel->execute([$now, $token, $now]);
        if ($cancelSteamId !== null && !$cancel->rowCount() && !ticket($db, $token)) {
            // A cancellation can arrive before an in-flight join has finished loading the rating.
            $remember = $db->prepare("INSERT INTO matchmaking_queue (token, steamid, elo, servers, created_at, expires_at, status)
                                       VALUES (?, ?, 0, ?, ?, ?, 'cancelled')");
            $remember->execute([$token, $cancelSteamId, '[]', $now, $now]);
        }
        return ['status' => 'cancelled'];
    }

    $player = ticket($db, $token);
    if ($player && ($player['expires_at'] <= $now || in_array($player['status'], ['cancelled', 'expired'], true))) {
        return ['status' => 'expired'];
    }
    if ($player && $player['status'] === 'matched') {
        return ['status' => 'matched', 'address' => $player['match_address']];
    }
    if (!$player) {
        if (!$join) {
            return ['status' => 'expired'];
        }
        $supersede = $db->prepare("UPDATE matchmaking_queue SET status = 'cancelled', expires_at = ?
                                    WHERE steamid = ? AND status = 'queued' AND expires_at > ?");
        $supersede->execute([$now, $join['steamid'], $now]);
        $insert = $db->prepare('INSERT INTO matchmaking_queue (token, steamid, elo, servers, created_at, expires_at)
                                 VALUES (?, ?, ?, ?, ?, ?)');
        $insert->execute([$token, $join['steamid'], $join['elo'], json_encode($join['servers'], JSON_THROW_ON_ERROR),
                          $now, $now + QUEUE_LEASE]);
        $player = $join;
        $player['created_at'] = $now;
    } else {
        $player['servers'] = json_decode($player['servers'], true, 16, JSON_THROW_ON_ERROR);
        foreach ($rejected as $address) {
            $player['servers'][$address]['retry_after'] = $now + SERVER_CHECK_RETRY;
        }
        $heartbeat = $db->prepare('UPDATE matchmaking_queue SET expires_at = ?, servers = COALESCE(?, servers) WHERE token = ?');
        $servers = $rejected ? json_encode($player['servers'], JSON_THROW_ON_ERROR) : null;
        $heartbeat->execute([$now + QUEUE_LEASE, $servers, $token]);
    }
    $player['servers'] = eligibleServers($player['servers'], $now);

    $live = $now - (int) $state['live_fetched_at'] <= LIVE_MAX_AGE
        ? json_decode($state['live_games'], true, 32, JSON_THROW_ON_ERROR)
        : [];
    $reservations = $db->prepare("SELECT DISTINCT match_address FROM matchmaking_queue
                                   WHERE status = 'matched' AND expires_at > ?");
    $reservations->execute([$now]);
    $reserved = array_fill_keys($reservations->fetchAll(PDO::FETCH_COLUMN), true);
    $relaxBefore = $now - RELAX_MATCH_AFTER;
    $relaxed = $player['created_at'] <= $relaxBefore;
    $match = liveOpponent($player, $live, $reserved, $relaxed);
    if (!$match) {
        foreach ($live as $game) {
            if (isAddress($game['server'] ?? null)) {
                $reserved[$game['server']] = true;
            }
        }
        $opponents = $db->prepare("SELECT token, steamid, elo, servers, created_at FROM matchmaking_queue
                                    WHERE status = 'queued' AND expires_at > ? AND token <> ?
                                    AND (? = 1 OR created_at <= ? OR elo BETWEEN ? AND ?)");
        $opponents->execute([$now, $token, (int) $relaxed, $relaxBefore,
                            $player['elo'] - MAX_ELO_DIFF, $player['elo'] + MAX_ELO_DIFF]);
        $pingRange = getenv('MM_PING_DIFF');
        $maxPingDiff = $pingRange !== false ? min(MAX_PING, max(0, (int) $pingRange)) : DEFAULT_PING_DIFF;
        $match = queueOpponent($player, $opponents, $reserved, $maxPingDiff, $now, $relaxBefore);
    }
    if (!$match) {
        return ['status' => 'queued'];
    }
    $verification = ['address' => $match['address'], 'steamid' => isset($match['token']) ? null : $match['steamid']];
    if ($verified === $verification) {
        return assignMatch($db, $token, $player, $match);
    }
    return ['verification' => $verification];
}

function handleRequest($request): array
{
    $action = $request['action'] ?? null;
    $token = $request['token'] ?? null;
    if (!in_array($action, ['join', 'poll', 'cancel'], true) ||
        !is_string($token) || !preg_match('/^[a-f0-9]{32}$/D', $token)) {
        throw new RequestError('invalid_request', 400);
    }

    $cancelSteamId = null;
    if ($action === 'join') {
        $steamid = $request['steamid'] ?? null;
        if (!isSteamId($steamid)) {
            throw new RequestError('invalid_steamid', 400);
        }
        $servers = readServerList($request['servers'] ?? null);
        if (!$servers) {
            return ['status' => 'no_servers'];
        }
    } elseif ($action === 'cancel' && isset($request['steamid'])) {
        if (!isSteamId($request['steamid'])) {
            throw new RequestError('invalid_steamid', 400);
        }
        $cancelSteamId = $request['steamid'];
    }

    $db = database();
    $join = null;
    $existing = $action !== 'cancel' ? ticket($db, $token) : null;
    if ($action === 'poll' && !$existing) {
        return ['status' => 'expired'];
    }
    if ($action === 'join' && !$existing) {
        $elo = duelElo($steamid);
        if ($elo === null) {
            return ['status' => 'unrated'];
        }
        $join = ['steamid' => $steamid, 'elo' => $elo, 'servers' => $servers];
    }
    if ($action !== 'cancel' && (!$existing || ($existing['status'] === 'queued' && $existing['expires_at'] > time()))) {
        refreshLiveGames($db);
    }

    $rejected = [];
    $verified = null;
    for ($checks = 0; ; $checks++) {
        $db->beginTransaction();
        try {
            $result = updateQueue($db, $action, $token, $join, $rejected, $verified, $cancelSteamId);
            $db->commit();
        } catch (Throwable $error) {
            $db->rollBack();
            throw $error;
        }
        $rejected = [];
        if (!isset($result['verification'])) {
            return $result;
        }
        if ($checks >= SERVER_CHECKS_PER_REQUEST) {
            return ['status' => 'queued'];
        }

        // Check QLStats outside the queue lock, then recompute the match before assigning it.
        $verification = $result['verification'];
        $verified = null;
        if (verifyMatchServer($verification)) {
            $verified = $verification;
        } else {
            $rejected[] = $verification['address'];
        }
    }
}
