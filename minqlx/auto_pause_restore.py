"""auto_pause_restore — пауза на 5 минут при вылете игрока и восстановление
его состояния по SteamID64 при возвращении.

Установка: положить в каталог minqlx-plugins и добавить `auto_pause_restore`
в cvar qlx_plugins. Работает на официальном QLDS + minqlx, клиенту ничего
ставить не нужно.

Восстанавливаются: позиция, скорость, набора оружия/патронов, текущее оружие,
здоровье, броня, powerups, holdable. Не восстанавливаются: угол обзора, счёт,
тайминги предметов и анимация — в minqlx для них нет сеттеров.
"""

import time

import minqlx

PAUSE_SECONDS = 300
SNAPSHOT_INTERVAL = 0.2


class auto_pause_restore(minqlx.Plugin):
    def __init__(self):
        super().__init__()
        self.add_hook("frame", self.handle_frame)
        self.add_hook("player_disconnect", self.handle_player_disconnect)
        self.add_hook("player_spawn", self.handle_player_spawn)
        self.add_hook("new_game", self.handle_new_game)
        self.add_hook("map", self.handle_map)

        self.live = {}       # steam_id -> последний снапшот активного игрока
        self.saved = {}      # steam_id -> замороженный снапшот вылетевшего
        self.pause_token = 0 # чтобы старый таймер не снял чужую паузу
        self.last_snapshot = 0.0

    @staticmethod
    def snapshot(p):
        return {
            "position": p.position(),
            "velocity": p.velocity(),
            "weapons": p.weapons(),
            "ammo": p.ammo(),
            "weapon": p.weapon(),
            "health": p.health,
            "armor": p.armor,
            "powerups": p.powerups(),
            "holdable": p.holdable,
        }

    def handle_frame(self):
        # Держать свежий снапшот: в момент disconnect структуры клиента уже
        # могут быть частично очищены, и читать состояние напрямую рискованно.
        now = time.monotonic()
        if now - self.last_snapshot < SNAPSHOT_INTERVAL:
            return
        self.last_snapshot = now
        for p in self.players():
            if p.connection_state == "active" and p.steam_id:
                self.live[p.steam_id] = self.snapshot(p)

    def handle_player_disconnect(self, player, reason):
        sid = player.steam_id
        if not sid:
            return  # бот

        snap = self.live.pop(sid, None)
        if snap is None:
            try:
                snap = self.snapshot(player)
            except Exception:
                return
        self.saved[sid] = snap

        self.pause_token += 1
        token = self.pause_token
        minqlx.Game.pause()

        @minqlx.delay(PAUSE_SECONDS)
        def unpause_later():
            if token == self.pause_token:
                minqlx.Game.unpause()

        unpause_later()

    def handle_player_spawn(self, player):
        sid = player.steam_id
        snap = self.saved.get(sid)
        # "free" — это активная команда в FFA, а не наблюдатель; ждём только
        # пока спавн-наблюдателя ("spectator") и в бою восстановим.
        if snap is None or player.team == "spectator":
            return

        del self.saved[sid]
        cid = player.id

        # Спавн ещё может перезаписать состояние — применяем следующим кадром.
        @minqlx.next_frame
        def restore():
            try:
                p = minqlx.Player(cid)
            except Exception:
                return
            if not p.valid or p.connection_state != "active":
                return

            minqlx.set_position(p.id, snap["position"])
            minqlx.set_velocity(p.id, snap["velocity"])
            minqlx.set_weapons(p.id, snap["weapons"])
            minqlx.set_ammo(p.id, snap["ammo"])
            p.weapon(snap["weapon"])
            p.health = snap["health"]
            p.armor = snap["armor"]
            minqlx.set_powerups(p.id, snap["powerups"])
            p.holdable = snap["holdable"]

        restore()

        # Игрок вернулся — пауза больше не нужна.
        self.pause_token += 1
        minqlx.Game.unpause()

    def handle_new_game(self):
        self.saved.clear()
        self.live.clear()

    def handle_map(self, mapname, factory):
        self.saved.clear()
        self.live.clear()
