'use strict';

const SHELL = 'quakezero-overlays';
const OFFLINE = '{"version":1,"connected":false}';
const EVENTS = ['state', 'frag', 'round_countdown', 'round_start', 'round_end', 'match_state', 'match_winner', 'chat', 'replay'];

if (typeof ServiceWorkerGlobalScope !== 'undefined') {
  const files = [
    '/score', '/frags', '/players', '/session', '/replay', '/streamer.css', '/streamer.js', '/panel.js', '/worker.js',
    '/game/fonts/handelgothic.ttf', '/game/fonts/notosans-regular.ttf',
    new Request('/', { headers: { Accept: 'text/html' } })
  ];

  self.addEventListener('install', event => {
    self.skipWaiting();
    event.waitUntil(caches.open(SHELL).then(cache => cache.addAll(files)));
  });
  self.addEventListener('activate', event => event.waitUntil(self.clients.claim()));
  self.addEventListener('fetch', event => {
    const path = new URL(event.request.url).pathname;

    if (event.request.method === 'GET' && path !== '/events' && path !== '/state' && !path.startsWith('/replays/')) {
      event.respondWith(fromGame(event.request));
    }
  });

  async function fromGame(request) {
    const cache = await caches.open(SHELL);

    try {
      const answer = await fetch(request);

      if (answer.ok) {
        cache.put(request, answer.clone());
      }
      return answer;
    } catch {
      return (await cache.match(request, { ignoreSearch: true })) || Response.error();
    }
  }
} else {
  const ports = new Set();
  let source = null;
  let state = OFFLINE;

  function send(type, data) {
    if (type === 'state') {
      state = data;
    }
    for (const port of ports) {
      port.postMessage({ type, data });
    }
  }

  function listen() {
    source = new EventSource('/events');
    for (const type of EVENTS) {
      source.addEventListener(type, event => send(type, event.data));
    }
    source.onerror = () => {
      send('state', OFFLINE);
      if (source.readyState === EventSource.CLOSED) {
        setTimeout(listen, 2000);
      }
    };
  }

  self.onconnect = event => {
    const port = event.ports[0];

    ports.add(port);
    port.onmessage = () => ports.delete(port);
    port.postMessage({ type: 'state', data: state });
    if (!source) {
      listen();
    }
  };
}
