'use strict';

const MODES = {
  ffa: 'Free For All', duel: 'Duel', race: 'Race', tdm: 'Team Deathmatch', ca: 'Clan Arena', ctf: 'Capture the Flag',
  '1fctf': 'One Flag CTF', ob: 'Overload', har: 'Harvester', ft: 'Freeze Tag', dom: 'Domination',
  ad: 'Attack and Defend', rr: 'Red Rover'
};
const ICONS = {
  gauntlet: 'iconw_gauntlet', mg: 'iconw_machinegun', sg: 'iconw_shotgun', gl: 'iconw_grenade', rl: 'iconw_rocket',
  lg: 'iconw_lightning', rg: 'iconw_railgun', pg: 'iconw_plasma', bfg: 'iconw_bfg', gh: 'iconw_grapple',
  ng: 'nailgun128', pl: 'proxmine', cg: 'chaingun128', hmg: 'weap_hmg'
};
const DEATHS = {
  water: 'drowned', slime: 'slime', lava: 'lava', crush: 'crushed', telefrag: 'telefrag', falling: 'fell',
  trigger_hurt: 'void', kamikaze: 'kamikaze', juiced: 'juiced', thaw: 'thawed'
};
const COLORS = ['#8a8a8a', '#ff5a4d', '#62d95f', '#f7d100', '#6c97ff', '#5ad8ea', '#e87be8', '#f0f0f0'];
const ROUNDS = ['ca', 'ft', 'ad'];
const TEAMS = ['tdm', 'ca', 'ctf', '1fctf', 'ob', 'har', 'ft', 'dom', 'ad'];
const FRAG_TIME = 6000;
const FRAG_ROWS = 5;

const kind = location.pathname.slice(1);
const root = document.getElementById('overlay');
let shown = '';

function el(tag, name, ...kids) {
  const node = document.createElement(tag);

  if (name) {
    node.className = name;
  }
  node.append(...kids);
  return node;
}

function picture(name, path) {
  const node = el('img', name);

  node.decoding = 'sync';
  node.alt = '';
  node.onerror = () => node.remove();
  node.src = '/game/' + path;
  return node;
}

function named(text, name = 'name') {
  const node = el('span', name);
  const parts = text.split(/\^([0-9a-zA-Z])/);

  parts.forEach((part, i) => {
    if (i % 2 === 0 && part) {
      const piece = el('span', '', part);

      if (i > 0) {
        piece.style.color = COLORS[(parts[i - 1].charCodeAt(0) - 48) & 7];
      }
      node.append(piece);
    }
  });
  return node;
}

function flag(country) {
  return /^[a-z]{2}$/i.test(country || '') ? picture('flag', `ui/assets/flags/${country.toLowerCase()}.png`) : '';
}

function minutes(ms) {
  const seconds = Math.max(0, Math.floor(ms / 1000));

  return `${Math.floor(seconds / 60)}:${String(seconds % 60).padStart(2, '0')}`;
}

function points(state, score) {
  if (state.gametype !== 'race') {
    return String(score);
  }
  return score > 0 && score < 0x7fffffff ? `${minutes(score)}.${String(score % 1000).padStart(3, '0')}` : '-';
}

function playing(state) {
  return state.players.filter(player => player.team !== 'spectator');
}

function byScore(state) {
  const race = state.gametype === 'race';
  const value = player => (race && player.score <= 0 ? Infinity : player.score);

  return playing(state).sort((a, b) => (race ? value(a) - value(b) : value(b) - value(a)) || a.id - b.id);
}

function middle(state) {
  const live = state.state === 'live' && state.round.number > 0 && ROUNDS.includes(state.gametype);
  const top = { warmup: 'Warmup', countdown: 'Get ready', intermission: 'Final' }[state.state] || minutes(state.elapsed);

  return { top, words: !/\d/.test(top), under: live ? `Round ${state.round.number}` : MODES[state.gametype] || '' };
}

function scoreView(state) {
  const view = { middle: middle(state), sides: [], list: [] };

  if (TEAMS.includes(state.gametype)) {
    view.sides = ['red', 'blue'].map(team => ({
      team,
      name: team === 'red' ? 'Red' : 'Blue',
      points: String(state.teams[team].score),
      alive: ROUNDS.includes(state.gametype) && state.state === 'live' ? state.teams[team].alive : -1,
      players: state.teams[team].players
    }));
  } else if (state.gametype === 'duel') {
    view.sides = playing(state).sort((a, b) => b.followed - a.followed || a.id - b.id).slice(0, 2).map(player => ({
      team: 'free', name: player.name, country: player.country, points: points(state, player.score), alive: -1
    }));
  } else {
    const order = byScore(state).map((player, i) => ({
      place: i + 1, name: player.name, country: player.country, you: player.followed, points: points(state, player.score)
    }));
    const own = order.findIndex(player => player.you);

    view.list = order.slice(0, 3);
    if (own > 2) {
      view.list[2] = order[own];
    }
  }
  return view;
}

function drawScore(view) {
  const clock = el('div', view.middle.words ? 'clock words' : 'clock', el('b', '', view.middle.top), el('i', '', view.middle.under));

  if (view.list.length) {
    return el('div', 'score list', clock, ...view.list.map(player => el('div', player.you ? 'side you' : 'side',
      el('u', '', String(player.place)), flag(player.country), named(player.name), el('b', '', player.points))));
  }
  return el('div', 'score', ...view.sides.flatMap((side, i) => {
    const alive = el('span', 'alive');
    const box = el('div', `side ${side.team} ${i ? 'right' : 'left'}`, flag(side.country), named(side.name), alive, el('b', '', side.points));

    for (let k = 0; side.alive >= 0 && k < side.players && k < 8; k++) {
      alive.append(el('s', k < side.alive ? 'on' : ''));
    }
    return i ? [box] : [box, clock];
  }));
}

function playersView(state) {
  const team = TEAMS.includes(state.gametype);
  const row = player => ({
    name: player.name, country: player.country, you: player.followed, points: points(state, player.score),
    kills: player.kills ?? 0, deaths: player.deaths ?? 0, damage: player.damageDone ?? 0, ping: player.ping ?? 0
  });
  const order = byScore(state);

  if (!team) {
    return [{ team: 'free', rows: order.slice(0, 10).map(row) }];
  }
  return ['red', 'blue'].map(name => ({ team: name, points: state.teams[name].score, rows: order.filter(player => player.team === name).slice(0, 8).map(row) }));
}

function drawPlayers(tables) {
  return el('div', 'players', ...tables.filter(table => table.rows.length).map(table => {
    const head = el('tr', '', el('th', 'who', table.team === 'free' ? 'Player' : table.team === 'red' ? 'Red' : 'Blue'),
      ...['Score', 'Frags', 'Deaths', 'Damage', 'Ping'].map(title => el('th', '', title)));
    const rows = table.rows.map(row => el('tr', row.you ? 'you' : '',
      el('td', 'who', el('div', '', flag(row.country), named(row.name))), el('td', 'points', row.points),
      el('td', '', String(row.kills)), el('td', '', String(row.deaths)),
      el('td', '', row.damage >= 1000 ? `${(row.damage / 1000).toFixed(1)}k` : String(row.damage)), el('td', '', String(row.ping))));

    return el('table', table.team, el('thead', '', head), el('tbody', '', ...rows));
  }));
}

function sessionView(state) {
  const total = state.session;
  const ratio = total.deaths ? total.frags / total.deaths : total.frags;

  return [
    ['Matches', String(total.matches)], ['Wins', String(total.wins)], ['Frags', String(total.frags)],
    ['Frags per death', ratio.toFixed(2)]
  ];
}

function drawSession(view) {
  return el('div', 'session', ...view.map(([name, value]) => el('div', '', el('b', '', value), el('i', '', name))));
}

const VIEWS = { score: [scoreView, drawScore], players: [playersView, drawPlayers], session: [sessionView, drawSession] };

function drawState(state) {
  const pair = VIEWS[kind];

  if (!pair) {
    return;
  }
  root.hidden = !state.connected;
  if (state.connected) {
    const view = pair[0](state);
    const key = JSON.stringify(view);

    if (key !== shown) {
      shown = key;
      root.replaceChildren(pair[1](view));
    }
  }
}

function drawFrag(frag) {
  const weapon = ICONS[frag.weapon] ? picture('weapon', `icons/${ICONS[frag.weapon]}.png`) : el('i', '', DEATHS[frag.mod] || 'died');
  const row = el('div', 'frag');

  if (!frag.suicide) {
    row.append(named(frag.killerName, `name ${frag.killerTeam}`));
  }
  row.append(weapon, named(frag.victimName, `name ${frag.victimTeam}`));
  root.hidden = false;
  root.append(row);
  while (root.children.length > FRAG_ROWS) {
    root.firstChild.remove();
  }
  setTimeout(() => {
    row.classList.add('gone');
    setTimeout(() => row.remove(), 400);
  }, FRAG_TIME);
}

function playReplay(replay) {
  const video = el('video');
  const box = el('div', 'replay', video, el('b', '', 'Replay'));
  const done = () => {
    root.hidden = true;
    setTimeout(() => box.remove(), 400);
  };

  video.muted = !new URLSearchParams(location.search).has('sound');
  video.onended = done;
  video.onerror = done;
  video.onplaying = () => { root.hidden = false; };
  video.src = `/replays/${encodeURIComponent(replay.name)}.mp4`;
  root.replaceChildren(box);
  video.play().catch(done);
}

function feed(type, data) {
  if (type === 'state') {
    drawState(data);
  } else if (type === 'frag' && kind === 'frags') {
    drawFrag(data);
  } else if (type === 'replay' && kind === 'replay') {
    playReplay(data);
  }
}

function listen() {
  if ('serviceWorker' in navigator) {
    navigator.serviceWorker.register('/worker.js').catch(() => {});
  }
  if ('SharedWorker' in window) {
    const worker = new SharedWorker('/worker.js');

    worker.port.onmessage = event => feed(event.data.type, JSON.parse(event.data.data));
    addEventListener('pagehide', () => worker.port.postMessage('bye'));
    return;
  }

  const source = new EventSource('/events');

  for (const type of ['state', 'frag', 'replay']) {
    source.addEventListener(type, event => feed(type, JSON.parse(event.data)));
  }
}

root.className = `at-${kind}`;
if (window.parent === window) {
  listen();
} else if (kind === 'replay') {
  root.append(el('div', 'replay', el('b', '', 'Replay')));
  root.hidden = false;
}
