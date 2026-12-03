// Copie l'état d'une room en cours dans server/data : un serveur relancé la reprend avec le même code.
// Usage : node sauver-room.js CODE [ws://127.0.0.1:8787]
'use strict';
const fs = require('fs'), path = require('path'), WebSocket = require('ws');
const code = String(process.argv[2] || '').toUpperCase().replace(/[^A-Z0-9]/g, '');
const ws = new WebSocket(process.argv[3] || 'ws://127.0.0.1:8787');
ws.on('open', () => ws.send(JSON.stringify({ t: 'join', code, name: 'Sauvegarde' })));
ws.on('error', e => { console.error(e.message); process.exit(1); });
ws.on('message', (d, bin) => {
  if (bin) return;
  const m = JSON.parse(d);
  if (m.t === 'error') { console.error(m.message); process.exit(1); }
  if (m.t !== 'welcome') return;
  const { tracks, bpm, midi, deleted } = m.state;
  const dir = process.env.LH_DATA || path.join(__dirname, 'data');
  fs.mkdirSync(dir, { recursive: true });
  fs.writeFileSync(path.join(dir, code + '.json'), JSON.stringify({ tracks, bpm, midi: midi || [], deleted: deleted || [] }));
  for (const t of Object.values(tracks)) console.log(`${t.id} : ${Object.keys(t.notes).length} notes, ${t.slots.filter(Boolean).map(s => s.plugin.name).join(', ') || 'piano'}`);
  ws.close();
  process.exit(0);
});
