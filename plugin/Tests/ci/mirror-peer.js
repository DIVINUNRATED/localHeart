// Faux participant : rejoint la room et renvoie la souris de l'autre telle quelle.
// Usage : node mirror-peer.js <dossier du serveur> <adresse ws> <code>
const path = require('path');
const WebSocket = require(path.resolve(process.argv[2], 'node_modules/ws'));
const [, , , url, code] = process.argv;
let old = false;
function connect() {
  const ws = new WebSocket(url);
  ws.on('open', () => ws.send(JSON.stringify({ t: 'join', room: code, code, name: 'Miroir' })));
  ws.on('message', (data, binary) => {
    if (binary) return;
    const m = JSON.parse(data);
    if (m.t === 'welcome') console.log('connecté');
    if (m.t === 'error') setTimeout(connect, 500);        // la room n'existe pas encore
    if (m.t === 'chat' && m.text === 'ancien') old = true;
    if (m.t === 'chat' && m.text === 'pars') process.exit(0);
    if (m.t !== 'presence') return;
    let cursor = m.cursor;
    if (old && cursor) cursor = { b: cursor.b, p: cursor.p };
    ws.send(JSON.stringify({ t: 'presence', focus: m.focus, track: m.track, cursor }));
  });
  ws.on('error', () => setTimeout(connect, 500));
}
connect();
setTimeout(() => process.exit(0), 180000);
