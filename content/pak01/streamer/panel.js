'use strict';

const TILES = [
  { kind: 'score', name: 'Scoreboard', width: 900, height: 80, about: 'Score, clock, and players still alive. Adapts to Duel, FFA, and team modes.' },
  { kind: 'session', name: 'Session', width: 560, height: 90, about: 'Matches, wins, and frags since you started the game.' },
  { kind: 'frags', name: 'Frag Feed', width: 520, height: 230, about: 'Each frag stays on screen for six seconds.' },
  { kind: 'players', name: 'Players', width: 1000, height: 310, about: 'Frags, damage, and ping for everyone in the match.' },
  { kind: 'replay', name: 'Instant Replay', width: 1920, height: 1080, about: 'Press your Replay key in the game to show the last few seconds. The overlay hides when the clip ends.' }
];
const NAMES = [['Visor', 'red', 'cl'], ['Anarki', 'red', 'se'], ['Slash', 'red', 'fr'], ['Major', 'red', 'us'],
  ['Sarge', 'blue', 'br'], ['Keel', 'blue', 'de'], ['Doom', 'blue', 'us'], ['Orbb', 'blue', 'jp']];
const FRAGS = [[0, 4, 'rl'], [5, 1, 'rg'], [2, 6, 'lg'], [7, 3, 'pg'], [0, 7, 'rg']];

const frames = {};
let live = false;
let started = false;

function sample() {
  const seconds = Math.floor(performance.now() / 1000);

  return {
    connected: true, gametype: 'ca', state: 'live', elapsed: 754000 + seconds * 1000, round: { number: 13 },
    teams: { red: { score: 7, players: 4, alive: 3 }, blue: { score: 5, players: 4, alive: 2 } },
    session: { matches: 7, wins: 5, draws: 0, frags: 143, deaths: 98, damageDone: 61240 },
    players: NAMES.map(([name, team, country], i) => ({
      id: i, name: i ? name : `^3${name}`, team, country, followed: !i, score: 31 - i * 3, kills: 22 - i * 2, deaths: 9 + (i % 4),
      damageDone: 4820 - i * 410, ping: 14 + i * 9
    }))
  };
}

function send(type, data) {
  for (const frame of Object.values(frames)) {
    if (frame.contentWindow.feed) {
      frame.contentWindow.feed(type, data);
    }
  }
}

function sampleFrag() {
  const [killer, victim, weapon] = FRAGS[Math.floor(performance.now() / 1500) % FRAGS.length];

  if (!live) {
    send('frag', { killerName: NAMES[killer][0], killerTeam: NAMES[killer][1], victimName: NAMES[victim][0], victimTeam: NAMES[victim][1], weapon, suicide: false });
  }
}

function showState(state) {
  const text = document.getElementById('state');

  live = state.connected;
  text.className = live ? 'on' : '';
  text.textContent = live ? `Playing on ${state.map}. The previews show your match.` : started
    ? 'Ready. The previews will show live data once you join a match.'
    : 'Start Quake Zero with Streamer Mode enabled. The previews show sample data.';
  send('state', live ? state : sample());
}

function tile({ kind, name, width, height, about }) {
  const link = `${location.origin}/${kind}`;
  const card = document.createElement('section');
  const drag = document.createElement('a');
  const frame = document.createElement('iframe');
  const copy = document.createElement('button');
  const title = document.createElement('h2');
  const text = document.createElement('p');
  const size = document.createElement('small');

  card.className = `tile ${kind}-tile`;
  drag.href = `${link}?${new URLSearchParams({ 'layer-name': `Quake Zero ${name}`, 'layer-width': width, 'layer-height': height })}`.replace(/\+/g, '%20');
  drag.title = `Drag ${name} into OBS`;
  drag.onclick = event => event.preventDefault();
  frame.src = `/${kind}`;
  frame.tabIndex = -1;
  frame.style.width = `${width}px`;
  frame.style.height = `${height}px`;
  drag.append(frame);
  title.textContent = name;
  text.textContent = about;
  size.textContent = `${width} × ${height}`;
  copy.textContent = 'Copy link';
  copy.onclick = async () => {
    await navigator.clipboard.writeText(link);
    copy.textContent = 'Copied';
    setTimeout(() => { copy.textContent = 'Copy link'; }, 1500);
  };
  card.append(drag, title, text, copy, size);
  document.getElementById('tiles').append(card);
  frames[kind] = frame;
  new ResizeObserver(() => {
    const scale = Math.min(drag.clientWidth / width, drag.clientHeight / height) * (kind === 'replay' ? 1 : 0.94);

    frame.style.transform = `translate(-50%, -50%) scale(${scale})`;
  }).observe(drag);
}

function listen() {
  const source = new EventSource('/events');

  source.addEventListener('state', event => {
    started = true;
    showState(JSON.parse(event.data));
  });
  source.addEventListener('frag', event => send('frag', JSON.parse(event.data)));
  source.addEventListener('replay', event => send('replay', JSON.parse(event.data)));
  source.onerror = () => {
    started = false;
    showState({ connected: false });
    if (source.readyState === EventSource.CLOSED) {
      setTimeout(listen, 2000);
    }
  };
}

TILES.forEach(tile);
addEventListener('load', () => {
  showState({ connected: false });
  setInterval(() => live || showState({ connected: false }), 1000);
  setInterval(sampleFrag, 1500);
  listen();
});
if ('serviceWorker' in navigator) {
  navigator.serviceWorker.register('/worker.js').catch(() => {});
}
