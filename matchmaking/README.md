# Quake Zero Duel Matchmaking

**Play Now!** starts a duel search from the main menu. The menu remains usable while the search runs. The search panel shows elapsed time and a cancel button. When the service finds a match, the client connects to the selected server.

The client uses `https://quakelive.ru/mm/index.php` by default. Sign in to Steam and select **Play Now!** to start a search.

## Deployment

1. Create a MySQL 8 database and import [`schema.sql`](schema.sql). Give the application user `SELECT`, `INSERT` and `UPDATE` privileges on that database.
2. Serve `matchmaking/public` over HTTPS with PHP and the `curl` and `pdo_mysql` extensions. Use a supported PHP release. The code is compatible with PHP 7.3 and later. The PHP process needs outbound HTTPS access to QLStats and a working CA certificate store.
3. Set `MM_DB_DSN`, `MM_DB_USER` and `MM_DB_PASSWORD` in the PHP process environment. An example DSN is `mysql:host=127.0.0.1;dbname=matchmaking;charset=utf8mb4`.
4. To use your own service, set `cl_matchmakingUrl` to its direct HTTPS endpoint in the Quake Zero console.

   ```text
   seta cl_matchmakingUrl "https://match.example.org/mm/index.php"
   ```

### Upgrade an existing queue

Skip this section if you imported the current schema. If your existing table already has `id`, `opponent_steamid` and `opponent_elo` but has no `status` column, run the following SQL once before deploying the updated PHP files.

```sql
ALTER TABLE matchmaking_queue
    ADD COLUMN status ENUM('queued', 'matched', 'cancelled', 'expired') NOT NULL DEFAULT 'queued' AFTER expires_at,
    DROP INDEX idx_queue_steamid_active,
    DROP INDEX idx_queue_active,
    ADD INDEX idx_queue_steamid_active (steamid, status, expires_at),
    ADD INDEX idx_queue_active (status, expires_at, elo);

UPDATE matchmaking_queue
SET status = CASE
    WHEN match_address IS NOT NULL THEN 'matched'
    WHEN elo = 0 THEN 'cancelled'
    ELSE 'expired'
END
WHERE match_address IS NOT NULL OR elo = 0 OR expires_at <= UNIX_TIMESTAMP();
```

The upgrade preserves existing rows. Historical searches without a match or a recorded cancellation marker are marked `expired` once their deadline has passed.

### Verify the endpoint

Use the full HTTPS URL to avoid a directory redirect. A status request for an unknown token exercises the queue database without calling QLStats or creating a ticket.

```sh
curl -i 'https://match.example.org/mm/index.php' \
  -H 'Content-Type: application/json' \
  --data '{"action":"poll","token":"bf76d563cd644ce5bd62e9a1ca769421"}'
```

The expected response is HTTP 200 with `{"status":"expired"}`. For HTTP 503, look for `Matchmaking [...]` in the PHP error log.

| Response status | What to check |
| --- | --- |
| `database_unavailable` | `pdo_mysql`, the database environment variables, the imported schema and the application user's privileges. |
| `rating_unavailable` | `curl`, the CA certificate store and outbound HTTPS access to QLStats. |

## How matchmaking works

The client sends its SteamID64 and the measured pings of empty, public IPv4 Duel servers at or below 50 ms. The service first looks for a suitable opponent on one of those servers in QLStats `nowplaying`. Before assigning a server, it checks `/api/server/{address}/players` to confirm that the candidate is the only player there. If `nowplaying` omits the opponent's rating, the service uses 1500 Elo for selection and history.

When pairing two players from the queue, the service chooses a shared server with the smallest ping difference. It breaks ties by minimizing the larger of the two pings. The roster check must confirm the server is empty. The service skips servers that QLStats does not track or whose roster it cannot verify.

Both ways of finding a match use the `MAX_ELO_DIFF` constant in [`matchmaking.php`](matchmaking.php), set to 150. The `MM_PING_DIFF` environment variable sets the maximum ping difference for queue pairs, with a default of 15 ms.

After seven minutes of waiting, the Elo difference limit is lifted. For a queue pair, the relaxed rules apply as soon as either player has waited seven minutes, with a maximum ping difference of 30 ms. Each player's ping to the selected server must still be 50 ms or less.

## Queue lifecycle

The client polls every three seconds. While clients are polling, the service refreshes the shared `nowplaying` cache at most once every 10 seconds. A queued ticket expires after 45 seconds without a renewal. A matched ticket can return its server for 30 seconds.

| Stored status | Meaning |
| --- | --- |
| `queued` | The ticket is waiting for a match. |
| `matched` | A match was assigned. This status remains after the server reservation expires. |
| `cancelled` | The client cancelled the search or a new search replaced it. |
| `expired` | The search timed out while waiting for a match. |

The client sends a cancellation when the player uses the cancel button, connects to a server manually or exits the game normally. Expired and cancelled tickets remain in the database. A match records `match_address`, `opponent_steamid` and `opponent_elo`. Queue pairings record these details for both players.

The service updates overdue tickets during queue activity. To update their stored status without incoming requests, schedule [`expire_queue.php`](expire_queue.php) on the hosting platform, for example once a minute. Give the CLI process the same database environment variables as the web service.

```sh
php /path/to/matchmaking/expire_queue.php
```

## HTTP API

All requests use `POST` with JSON. Each search uses a random 32-character hexadecimal `token`, which the client reuses when retrying that search.

| Action | Fields in addition to `action` and `token` |
| --- | --- |
| `join` | `steamid` as a string and `servers` as an array of objects containing `address`, `ping` and `empty`. |
| `poll` | None. |
| `cancel` | `steamid` allows cancellation to take effect even if it arrives before the corresponding `join`. |

A successful assignment returns `{"status":"matched","address":"203.0.113.1:27960"}`. The matchmaker reserves the selected server within its own queue. The Quake Live server controls who can actually join.

The token protects operations on a ticket. The service currently trusts the SteamID and pings supplied by the client. A public deployment needs Steam account ownership verification and request rate limiting.
