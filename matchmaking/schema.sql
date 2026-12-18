CREATE TABLE matchmaking_state (
    id TINYINT UNSIGNED PRIMARY KEY,
    live_games JSON NOT NULL,
    live_fetched_at BIGINT UNSIGNED NOT NULL DEFAULT 0,
    live_next_fetch BIGINT UNSIGNED NOT NULL DEFAULT 0
) ENGINE=InnoDB;

INSERT INTO matchmaking_state (id, live_games) VALUES (1, '[]');

CREATE TABLE matchmaking_queue (
    id BIGINT UNSIGNED NOT NULL AUTO_INCREMENT PRIMARY KEY,
    token CHAR(32) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
    steamid CHAR(17) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
    elo SMALLINT UNSIGNED NOT NULL,
    servers JSON NOT NULL,
    created_at BIGINT UNSIGNED NOT NULL,
    expires_at BIGINT UNSIGNED NOT NULL,
    status ENUM('queued', 'matched', 'cancelled', 'expired') NOT NULL DEFAULT 'queued',
    match_address VARCHAR(21) CHARACTER SET ascii COLLATE ascii_bin NULL,
    opponent_steamid CHAR(17) CHARACTER SET ascii COLLATE ascii_bin NULL,
    opponent_elo SMALLINT UNSIGNED NULL,
    UNIQUE KEY uq_queue_token (token),
    INDEX idx_queue_steamid_active (steamid, status, expires_at),
    INDEX (expires_at),
    INDEX idx_queue_active (status, expires_at, elo)
) ENGINE=InnoDB;
