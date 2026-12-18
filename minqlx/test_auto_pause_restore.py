"""Лёгкий self-check плагина без реального QLDS/minqlx: подменяем minqlx
заглушками и прогоняем сценарии disconnect/return/таймер/Appearance.

Запуск: python minqlx/test_auto_pause_restore.py
"""

import importlib.util
import sys
import types
from pathlib import Path

HERE = Path(__file__).resolve().parent
H = types.SimpleNamespace(
    now=0.0, players=[], hooks=[], calls=[], delayed=[], nextframe=[], restored={}
)


class Player:
    def __init__(self, sid, team="red", state="active", valid=True):
        self.id = sid % 1000
        self.steam_id = sid
        self.team = team
        self.connection_state = state
        self.valid = valid
        self.health = 100
        self.armor = 25
        self.holdable = None
        self.weapon_name = "mg"
        self.pos = (1, 2, 3)
        self.vel = (4, 5, 6)
        self.weaps = ("g", "rl")
        self.ammo_vals = (10, 25)
        self.pus = ("quad", 5000)

    def position(self):
        return self.pos

    def velocity(self):
        return self.vel

    def weapons(self):
        return self.weaps

    def ammo(self):
        return self.ammo_vals

    def weapon(self, new=None):
        if new is None:
            return self.weapon_name
        self.weapon_name = new
        return None

    def powerups(self):
        return self.pus

    @property
    def holdable(self):
        return self._holdable

    @holdable.setter
    def holdable(self, value):
        self._holdable = value
        H.restored["holdable"] = value


class Plugin:
    def __init__(self):
        pass

    def add_hook(self, event, handler, **kwargs):
        H.hooks.append(event)

    def players(self):
        return H.players


class Game:
    @classmethod
    def pause(cls):
        H.calls.append("pause")

    @classmethod
    def unpause(cls):
        H.calls.append("unpause")


def delay(seconds):
    def wrap(func):
        def run(*args, **kwargs):
            H.delayed.append((seconds, func, args, kwargs))
        return run
    return wrap


def next_frame(func):
    def run(*args, **kwargs):
        H.nextframe.append((func, args, kwargs))
    return run


def recorder(name):
    def f(*args, **kwargs):
        H.calls.append(name)
        H.restored[name] = args[1] if len(args) > 1 else None
    return f


fake = types.ModuleType("minqlx")
fake.Plugin = Plugin
fake.Game = Game
fake.delay = delay
fake.next_frame = next_frame
for name in ("set_position", "set_velocity", "set_weapons", "set_ammo", "set_weapon", "set_powerups", "set_holdable"):
    setattr(fake, name, recorder(name))
fake.Player = lambda cid: next((p for p in H.players if p.id == cid), None)
fake_time = types.ModuleType("time")
fake_time.monotonic = lambda: H.now
sys.modules["minqlx"] = fake
sys.modules["time"] = fake_time
spec = importlib.util.spec_from_file_location("apr", HERE / "auto_pause_restore.py")
apr = importlib.util.module_from_spec(spec)
spec.loader.exec_module(apr)


def fresh():
    H.hooks.clear(); H.calls.clear(); H.delayed.clear(); H.nextframe.clear(); H.restored.clear()
    H.players.clear(); H.now = 0.0
    plug = apr.auto_pause_restore()
    plug.last_snapshot = -1.0
    return plug


def frame(plug):
    H.now += 1.0
    plug.handle_frame()


def fire_nextframe():
    while H.nextframe:
        func, args, kwargs = H.nextframe.pop(0)
        func(*args, **kwargs)


# 1. хуки и базовый сценарий вылет -> возврат
plug = fresh()
p = Player(111)
p.pos, p.vel, p.weaps, p.ammo_vals, p.weapon_name, p.health, p.armor, p.holdable = (
    (7, 8, 9), (1, 1, 1), ("lg", "pg"), (40, 15), "lg", 77, 88, "medkit"
)
H.players.append(p)
frame(plug)
assert p.steam_id in plug.live
plug.handle_player_disconnect(p, "disconnect")
assert p.steam_id in plug.saved and H.calls.count("pause") == 1
assert H.delayed and H.delayed[0][0] == 300

# игрок вернулся: сначала спавн зрителем, затем в FFA-команду "free"
H.players[:] = [Player(111, team="spectator")]
plug.handle_player_spawn(H.players[0])
assert 111 in plug.saved and not H.nextframe and not H.calls.count("unpause")
H.players[0].team = "free"
plug.handle_player_spawn(H.players[0])
assert not plug.saved
assert H.calls.count("unpause") == 1
fire_nextframe()
assert H.restored["set_position"] == (7, 8, 9)
assert H.restored["set_velocity"] == (1, 1, 1)
assert H.restored["set_weapons"] == ("lg", "pg")
assert H.restored["set_ammo"] == (40, 15)
assert H.restored["holdable"] == "medkit"
assert H.players[0].weapon_name == "lg"
print("OK 1: disconnect -> pause(300) -> return -> restore by SteamID")

# 2. просроченный таймер не снимает чужую паузу
plug = fresh()
p1, p2 = Player(1), Player(2)
H.players.extend([p1, p2])
frame(plug)
plug.handle_player_disconnect(p1, "x")
plug.handle_player_disconnect(p2, "x")
H.delayed[0][1]()  # старый таймер
assert H.calls.count("unpause") == 0
H.delayed[1][1]()  # актуальный таймер
assert H.calls.count("unpause") == 1
print("OK 2: старый таймер проигнорирован")

# 3. бот и spectator не трогают паузу/восстановление
plug = fresh()
bot = Player(0)
H.players.append(bot)
plug.handle_player_disconnect(bot, "bot")
assert "pause" not in H.calls
plug.saved[555] = {"x": 1}
spec_player = Player(555, team="spectator")
plug.handle_player_spawn(spec_player)
assert not H.nextframe and 555 in plug.saved
print("OK 3: бот и зритель проигнорированы")

# 4. смена карты/новой игры чистит кэш
plug = fresh()
plug.saved[1] = {"x": 1}
plug.live[2] = {"x": 2}
plug.handle_map("dm06", "ffa")
assert not plug.saved and not plug.live
plug.saved[1] = {"x": 1}
plug.handle_new_game()
assert not plug.saved
print("OK 4: кэш очищается на map/new_game")

print("ALL CHECKS PASSED")
