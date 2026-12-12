// localHeart — serveur de session collaborative
// Garde l'état partagé de chaque salon (pistes, notes, rack de plugins)
// et relaie les modifs, la présence et l'audio rendu entre les participants.
//
// Lancement :  node server.js [port]      (port par défaut : 8787)

'use strict';
const http = require('http');
const fs = require('fs');
const path = require('path');
const { WebSocketServer } = require('ws');

const PORT = parseInt(process.argv[2] || process.env.PORT || '8787', 10);
const DATA_DIR = process.env.LH_DATA || path.join(__dirname, 'data');
const SLOT_COUNT = 64; // rack : instruments (en parallèle) + effets (en série)
const MAX_INSERTS = 100, FX_SLOTS = 16; // mixer : Master (0) + inserts, effets par insert
const SAMPLE_DIR = path.join(DATA_DIR, 'samples');      // samples partagés (par empreinte du fichier)
const MAX_SAMPLE = 64 * 1024 * 1024;
const SERVER_ID = require('crypto').randomBytes(8).toString('hex'); // change à chaque lancement

fs.mkdirSync(DATA_DIR, { recursive: true });

const COLORS = ['#ff4d6d', '#4dabff', '#5be37d', '#ffc14d', '#c77dff', '#4de3d6', '#ff8a4d', '#f0f0f0'];

/** rooms (lancées uniquement) : code -> { code, users, tracks, bpm, avail, needs } */
const rooms = new Map();
let nextUserId = 1;

function safeName(s) { return String(s || '').replace(/[^a-zA-Z0-9_-]/g, '_').slice(0, 64) || 'room'; }

// --- Codes de room ------------------------------------------------------------
// Une room existe seulement tant qu'elle est lancée : quelqu'un la crée (un code est
// généré), les autres la rejoignent avec ce code. Quand tout le monde est parti, elle
// reste ouverte ROOM_GRACE_MS (le temps d'une coupure réseau) puis elle est fermée.
const CODE_ALPHABET = 'ABCDEFGHJKLMNPQRSTUVWXYZ23456789'; // sans 0/O ni 1/I
const ROOM_GRACE_MS = 60 * 1000;

function normaliseCode(c) { return String(c || '').toUpperCase().replace(/[^A-Z0-9]/g, '').slice(0, 12); }

function newCode() {
  for (;;) {
    let c = '';
    for (let i = 0; i < 6; i++) c += CODE_ALPHABET[Math.floor(Math.random() * CODE_ALPHABET.length)];
    if (!rooms.has(c)) return c;
  }
}

function emptySong() { return { patterns: {}, clips: {}, lanes: {} }; }

function createRoom(code) {
  const r = { code, users: new Map(), tracks: {}, deleted: [], bpm: 0, midi: [], song: emptySong(), mixer: {}, avail: {}, needs: {}, sampleWait: {}, saveTimer: null, closeTimer: null };
  rooms.set(code, r);
  log(`[${code}] room créée`);
  return r;
}

// Serveur relancé pendant une session : les rooms récentes sont relues, et chacun
// s'y reconnecte tout seul avec le même code.
function restoreRooms() {
  for (const f of fs.readdirSync(DATA_DIR)) {
    if (!f.endsWith('.json')) continue;
    const file = path.join(DATA_DIR, f);
    try {
      const code = f.slice(0, -5);
      if (normaliseCode(code) !== code || Date.now() - fs.statSync(file).mtimeMs > 12 * 3600 * 1000) continue;
      const d = JSON.parse(fs.readFileSync(file, 'utf8'));
      const r = createRoom(code);
      r.tracks = d.tracks || {};
      r.deleted = d.deleted || [];
      r.bpm = d.bpm || 0;
      r.midi = d.midi || [];
      r.song = Object.assign(emptySong(), d.song || {});
      r.mixer = d.mixer || {};
      closeRoomLater(r);
    } catch (e) { log(`room ${f} illisible : ${e.message}`); }
  }
}

function closeRoomLater(room) {
  clearTimeout(room.closeTimer);
  room.closeTimer = setTimeout(() => {
    if (room.users.size > 0) return;
    rooms.delete(room.code);
    clearTimeout(room.saveTimer);
    fs.unlink(path.join(DATA_DIR, safeName(room.code) + '.json'), () => {});
    log(`[${room.code}] room fermée (plus personne)`);
  }, ROOM_GRACE_MS);
}

function scheduleSave(room) {
  if (room.saveTimer) return;
  room.saveTimer = setTimeout(() => {
    room.saveTimer = null;
    fs.writeFile(path.join(DATA_DIR, safeName(room.code) + '.json'),
      JSON.stringify({ tracks: room.tracks, deleted: room.deleted, bpm: room.bpm, midi: room.midi, song: room.song, mixer: room.mixer }),
      err => { if (err) log(`[${room.code}] sauvegarde impossible : ${err.message}`); });
  }, 2000);
}

function log(...a) { console.log(new Date().toISOString().slice(11, 19), ...a); }

function ensureTrack(room, id) {
  if (!room.tracks[id]) {
    room.tracks[id] = { id, loopBeats: 16, notes: {}, slots: [] };
  }
  return room.tracks[id];
}

function publicUser(u) { return { id: u.id, name: u.name, color: u.color, focus: u.focus, track: u.track, cursor: u.cursor, live: u.live, lock: u.lock }; }

function send(ws, obj) { if (ws.readyState === 1) ws.send(JSON.stringify(obj)); }
function broadcast(room, obj, exceptId) {
  const s = JSON.stringify(obj);
  for (const u of room.users.values()) if (u.id !== exceptId && u.ws.readyState === 1) u.ws.send(s);
}

// Applique une opération à l'état du salon. Renvoie l'id de piste touchée (ou null si op invalide).
function applyOp(room, op, fromId) {
  if (op && op.type === 'bpm') {          // tempo de la session (pas lié à une piste)
    const b = Number(op.bpm);
    if (!(b >= 20 && b <= 999)) return null;
    room.bpm = b;
    scheduleSave(room);
    return '';
  }
  if (op && op.type === 'midi_add') {     // bibliothèque MIDI partagée de la room
    const m = op.midi;
    if (!m || !m.id || !Array.isArray(m.notes) || m.notes.length > 20000) return null;
    if (room.midi.length >= 200) return null;
    room.midi = room.midi.filter(x => x.id !== m.id);
    room.midi.push({ id: String(m.id), name: String(m.name || 'MIDI').slice(0, 80), by: fromId,
                     beats: Number(m.beats) || 16, notes: m.notes });
    return '';
  }
  if (op && op.type === 'midi_del') {
    room.midi = room.midi.filter(x => x.id !== op.id);
    return '';
  }
  // Patterns et playlist (partagés, pas liés à une piste)
  if (op && ['pat_set', 'pat_del', 'clip_set', 'clip_del', 'lane_set'].includes(op.type)) {
    const song = room.song;
    switch (op.type) {
      case 'pat_set':
        if (!op.pat || !op.pat.id || Object.keys(song.patterns).length >= 999) return null;
        song.patterns[String(op.pat.id)] = op.pat;
        break;
      case 'pat_del': {
        const id = String(op.id || '');
        delete song.patterns[id];
        for (const [cid, c] of Object.entries(song.clips)) if (c.pat === id) delete song.clips[cid];
        for (const tr of Object.values(room.tracks))
          for (const [nid, n] of Object.entries(tr.notes || {})) if ((n.pat || 'P1') === id) delete tr.notes[nid];
        break;
      }
      case 'clip_set':
        if (!op.clip || !op.clip.id || Object.keys(song.clips).length >= 20000) return null;
        song.clips[String(op.clip.id)] = op.clip;
        break;
      case 'clip_del':
        delete song.clips[String(op.id || '')];
        break;
      case 'lane_set': {
        const i = op.idx | 0;
        if (i < 0 || i >= 500 || !op.lane) return null;
        song.lanes[i] = op.lane;
        break;
      }
    }
    scheduleSave(room);
    return '';
  }
  // Mixer (partagé, pas lié à une piste)
  if (op && typeof op.type === 'string' && (op.type.startsWith('mix_') || op.type.startsWith('mfx_'))) {
    const i = op.idx | 0;
    if (i < 0 || i >= MAX_INSERTS) return null;
    const mx = room.mixer;
    if (op.type === 'mix_del') {
      if (i === 0) return null;
      delete mx[i];
      scheduleSave(room);
      return '';
    }
    const ins = mx[i] || (mx[i] = { fx: {} });
    if (op.type === 'mix_set') {
      if (!op.ins || typeof op.ins !== 'object') return null;
      const fx = ins.fx || {};
      mx[i] = Object.assign({}, op.ins, { fx });
      scheduleSave(room);
      return '';
    }
    const s = op.slot | 0;
    if (s < 0 || s >= FX_SLOTS) return null;
    ins.fx = ins.fx || {};
    switch (op.type) {
      case 'mfx_set':
        if (op.fx && op.fx.plugin) ins.fx[s] = Object.assign({}, op.fx, { params: op.fx.params || {} });
        else delete ins.fx[s];
        break;
      case 'mfx_state':
        if (!ins.fx[s]) return null;
        ins.fx[s].state = op.state || null;
        ins.fx[s].params = {};
        break;
      case 'mfx_param':
        if (!ins.fx[s]) return null;
        ins.fx[s].params[String(op.p)] = Number(op.v);
        break;
      case 'mfx_opt':
        if (!ins.fx[s]) return null;
        ins.fx[s].on = op.on !== false;
        ins.fx[s].mix = Math.max(0, Math.min(1, Number(op.mix)));
        break;
      default:
        return null;
    }
    scheduleSave(room);
    return '';
  }
  if (!op || typeof op.track !== 'string' || !op.track) return null;
  if (op.type === 'track_del') {          // piste supprimée (ou renommée : op.to)
    delete room.tracks[op.track];
    delete room.avail[op.track];
    delete room.needs[op.track];
    if (!room.deleted.includes(op.track)) room.deleted.push(op.track);
    room.deleted = room.deleted.slice(-200);
    scheduleSave(room);
    return '';
  }
  const tr = ensureTrack(room, op.track);
  room.deleted = room.deleted.filter(t => t !== op.track);
  switch (op.type) {
    case 'track': // création / déclaration de piste
      break;
    case 'note_set':
      if (!op.note || !op.note.id) return null;
      tr.notes[op.note.id] = op.note;
      break;
    case 'note_del':
      delete tr.notes[op.id];
      break;
    case 'chan_set':
      tr.chan = { vol: Number(op.vol) || 0, pan: Number(op.pan) || 0, pitch: Number(op.pitch) || 0,
                  col: op.col !== undefined ? Number(op.col) || 0 : (tr.chan && tr.chan.col) || 0,
                  ins: op.ins !== undefined ? Math.max(0, Math.min(MAX_INSERTS - 1, op.ins | 0)) : (tr.chan && tr.chan.ins) || 0 };
      break;
    case 'patch_set':
      if (typeof op.patch !== 'string' || op.patch.length > 400000) return null;
      tr.patch = op.patch;
      break;
    case 'loop_len':
      tr.loopBeats = Math.max(1, Math.min(4096, Number(op.beats) || 16));
      break;
    case 'slot_set': {
      const i = op.idx | 0;
      if (i < 0 || i >= SLOT_COUNT) return null;
      while (tr.slots.length <= i) tr.slots.push(null);
      tr.slots[i] = op.plugin ? { plugin: op.plugin, state: op.state || null, params: {}, by: fromId } : null;
      break;
    }
    case 'slot_state': {
      const s = tr.slots[op.idx | 0];
      if (!s) return null;
      s.state = op.state || null;
      s.params = {};
      break;
    }
    case 'param': {
      const s = tr.slots[op.idx | 0];
      if (!s) return null;
      s.params[String(op.p)] = Number(op.v);
      break;
    }
    default:
      return null;
  }
  scheduleSave(room);
  return op.track;
}

// --- Rendu des plugins manquants -----------------------------------------
// Pour chaque piste, "avail" = participants qui ont tous les plugins de la piste.
// "needs" = participants à qui il en manque et qui veulent recevoir le son rendu.
function pickRenderer(room, track) {
  const set = room.avail[track];
  if (!set) return null;
  for (const u of room.users.values()) if (set.has(u.id)) return u; // ordre d'arrivée
  return null;
}

function dispatchRenderJobs(room, track) {
  const needs = room.needs[track];
  if (!needs || needs.size === 0) return;
  const r = pickRenderer(room, track);
  for (const [uid, req] of needs) {
    const u = room.users.get(uid);
    if (!u) { needs.delete(uid); continue; }
    send(u.ws, { t: 'renderer', track, id: r ? r.id : null, name: r ? r.name : null });
    // priv : celui qui demande est en « Lock in », ce sont ses notes à lui qu'il faut calculer
    if (r && r.id !== uid) send(r.ws, { t: 'render_job', track, for: uid, bpm: req.bpm, sr: req.sr, priv: req.priv, play: req.play });
    if (process.env.LH_DEBUG) log(`[${room.code}] rendu « ${track} » pour ${u.name} -> ${r ? r.name : 'personne'}`);
  }
}

// Qui n'a pas les plugins d'une piste : les autres savent alors s'il faut envoyer du vrai son en direct
function broadcastNeeds(room, track) {
  broadcast(room, { t: 'needs', track, ids: [...(room.needs[track] ? room.needs[track].keys() : [])] });
}

// --- Serveur ----------------------------------------------------------------
const httpServer = http.createServer((req, res) => {
  // « id » : pour qu'un plugin sur cette même machine reconnaisse son serveur et lui parle sans passer par Internet.
  // Les codes des rooms et les noms ne sont donnés qu'à cette machine, pas aux visiteurs du tunnel.
  const outside = req.headers['x-forwarded-for'] !== undefined;
  const summary = outside ? rooms.size
    : [...rooms.values()].map(r => ({ room: r.code, users: [...r.users.values()].map(u => u.name), tracks: Object.keys(r.tracks) }));
  res.writeHead(200, { 'content-type': 'application/json; charset=utf-8' });
  res.end(JSON.stringify({ app: 'localHeart', id: SERVER_ID, ok: true, rooms: summary }, null, 2));
});

const wss = new WebSocketServer({ server: httpServer, maxPayload: 128 * 1024 * 1024 });

wss.on('connection', (ws, req) => {
  let room = null;
  let me = null;
  ws.isAlive = true;
  ws.on('pong', () => { ws.isAlive = true; });

  ws.on('message', (data, isBinary) => {
    if (isBinary) {
      if (process.env.LH_DEBUG) log(`binaire reçu ${data.length} octets de ${me ? me.name : "?"}`);
      // Trame binaire : [u32 LE longueur JSON][JSON][données]
      if (!room || !me || data.length < 4) return;
      const len = data.readUInt32LE(0);
      if (len > data.length - 4) return;
      let hdr;
      try { hdr = JSON.parse(data.subarray(4, 4 + len).toString('utf8')); } catch (_) { return; }
      if (hdr.t === 'sample_put') { storeSample(room, me, hdr, data.subarray(4 + len)); return; }
      const live = hdr.to === '*needs';   // son en direct : à tous ceux qui écoutent sans avoir les plugins
      const targets = live
        ? [...(room.needs[hdr.track] ? room.needs[hdr.track].keys() : [])].map(id => room.users.get(id)).filter(u => u && u.id !== me.id && u.live && !u.lock)
        : [room.users.get(hdr.to)].filter(Boolean);
      if (targets.length === 0 || (live && me.lock)) return;
      hdr.from = me.id;
      const h = Buffer.from(JSON.stringify(hdr), 'utf8');
      const out = Buffer.alloc(4 + h.length + (data.length - 4 - len));
      out.writeUInt32LE(h.length, 0);
      h.copy(out, 4);
      data.copy(out, 4 + h.length, 4 + len);
      for (const u of targets) if (u.ws.readyState === 1) u.ws.send(out, { binary: true });
      if (!live) log(`[${room.code}] son rendu « ${hdr.track} » ${me.name} -> ${targets[0].name} (${Math.round(out.length / 1024)} Ko)`);
      else if (hdr.end) log(`[${room.code}] son en direct « ${hdr.track} » ${me.name} -> ${targets.map(u => u.name).join(', ')}`);
      return;
    }

    let msg;
    try { msg = JSON.parse(data.toString('utf8')); } catch (_) { return; }

    if (msg.t === 'ping') { if (ws.readyState === 1) ws.send('{"t":"pong"}'); return; }   // mesure du réseau

    if (msg.t === 'create' || msg.t === 'join') {
      if (room) return;
      if (msg.t === 'create') {
        // Un code précis peut être demandé (tests) s'il est libre
        const wanted = normaliseCode(msg.code);
        room = createRoom(wanted.length >= 4 && !rooms.has(wanted) ? wanted : newCode());
      } else {
        room = rooms.get(normaliseCode(msg.code));
        if (!room) {
          send(ws, { t: 'error', code: 'room_not_found',
                     message: 'Aucune room lancée avec ce code. Vérifie le code, ou demande à ton pote de créer la room.' });
          return;
        }
      }
      clearTimeout(room.closeTimer);
      const usedColors = new Set([...room.users.values()].map(u => u.color));
      const color = msg.color || COLORS.find(c => !usedColors.has(c)) || COLORS[nextUserId % COLORS.length];
      me = { id: 'u' + (nextUserId++), name: String(msg.name || 'Anonyme').slice(0, 32), color, focus: '', track: '', cursor: null, live: false, lock: false, ws };
      room.users.set(me.id, me);
      send(ws, { t: 'welcome', room: room.code, you: publicUser(me), users: [...room.users.values()].map(publicUser), state: {
        tracks: room.tracks, bpm: room.bpm, midi: room.midi, deleted: room.deleted, song: room.song, mixer: room.mixer,
        needs: Object.fromEntries(Object.entries(room.needs).map(([t, m]) => [t, [...m.keys()]])),
      } });
      broadcast(room, { t: 'user_join', user: publicUser(me) }, me.id);
      log(`[${room.code}] + ${me.name} (${me.id}) — ${room.users.size} connecté(s)`);
      return;
    }
    if (!room || !me) return;

    switch (msg.t) {
      case 'op': {
        const track = applyOp(room, msg.op, me.id);
        if (track === null) return;
        // Renvoyé à TOUT LE MONDE (y compris l'auteur) : l'ordre du serveur fait foi.
        broadcast(room, { t: 'op', from: me.id, seq: msg.seq, op: msg.op });
        if (track) dispatchRenderJobs(room, track);
        break;
      }
      case 'sample_get':                  // un sample qu'on n'a pas encore
        sendSample(room, me, String(msg.id || ''));
        break;
      case 'presence':
        me.focus = String(msg.focus || '').slice(0, 120);
        me.track = String(msg.track || '').slice(0, 64);
        me.cursor = msg.cursor || null;
        broadcast(room, { t: 'presence', id: me.id, focus: me.focus, track: me.track, cursor: me.cursor }, me.id);
        break;
      case 'mode':                        // écoute en direct / Lock in
        me.live = !!msg.live;
        me.lock = !!msg.lock;
        broadcast(room, { t: 'mode', id: me.id, live: me.live, lock: me.lock });
        break;
      case 'live':                        // notes essayées, clavier, lecture : à ceux qui écoutent
        if (me.lock) break;
        for (const u of room.users.values())
          if (u.id !== me.id && u.live && !u.lock) send(u.ws, { t: 'live', from: me.id, d: msg.d });
        break;
      case 'avail': {
        if (process.env.LH_DEBUG) log(`[${room.code}] ${me.name} avail « ${msg.track} » = ${msg.ok}`);
        const set = room.avail[msg.track] || (room.avail[msg.track] = new Set());
        if (msg.ok) set.add(me.id); else set.delete(me.id);
        if (msg.ok && room.needs[msg.track] && room.needs[msg.track].delete(me.id)) broadcastNeeds(room, msg.track);
        dispatchRenderJobs(room, msg.track);
        break;
      }
      case 'render_request': {
        const needs = room.needs[msg.track] || (room.needs[msg.track] = new Map());
        const isNew = !needs.has(me.id);
        needs.set(me.id, { bpm: Number(msg.bpm) || 120, sr: Number(msg.sr) || 48000, priv: msg.priv, play: msg.play });
        if (isNew) broadcastNeeds(room, msg.track);
        dispatchRenderJobs(room, msg.track);
        break;
      }
      case 'render_cancel':
        if (room.needs[msg.track] && room.needs[msg.track].delete(me.id)) broadcastNeeds(room, msg.track);
        break;
      case 'chat':
        broadcast(room, { t: 'chat', id: me.id, name: me.name, text: String(msg.text || '').slice(0, 500) });
        break;
    }
  });

  ws.on('close', () => {
    if (!room || !me) return;
    room.users.delete(me.id);
    const touched = [];
    for (const [tr, set] of Object.entries(room.avail)) if (set.delete(me.id)) touched.push(tr);
    for (const [tr, needs] of Object.entries(room.needs)) if (needs.delete(me.id)) broadcastNeeds(room, tr);
    broadcast(room, { t: 'user_leave', id: me.id });
    for (const tr of touched) dispatchRenderJobs(room, tr);
    log(`[${room.code}] - ${me.name} (${me.id}) — ${room.users.size} connecté(s)`);
    if (room.users.size === 0) closeRoomLater(room);
  });
});

// Ping régulier pour garder les connexions ouvertes (tunnels, box internet…)
setInterval(() => {
  for (const ws of wss.clients) {
    if (!ws.isAlive) { ws.terminate(); continue; }
    ws.isAlive = false;
    try { ws.ping(); } catch (_) {}
  }
}, 20000);

restoreRooms();
httpServer.listen(PORT, () => {
  log(`localHeart serveur prêt sur le port ${PORT}`);
  log(`Local :      ws://localhost:${PORT}`);
  log(`Pour ton pote : lance un tunnel (voir README) et donne-lui l'adresse.`);
});

// --- Samples partagés --------------------------------------------------------
// Chaque sample est identifié par l'empreinte de son fichier (« 3f2a…c1.wav ») : le même fichier
// n'est envoyé qu'une fois. Qui en a besoin le demande ; si le serveur ne l'a pas, il le réclame
// aux autres participants, puis le fait suivre.
function sampleFile(id) {
  if (!/^[0-9a-f]{16,64}\.[a-z0-9]{2,5}$/.test(id)) return null;
  return path.join(SAMPLE_DIR, id);
}

function sendSampleTo(u, id, buf, name) {
  if (!u || u.ws.readyState !== 1) return;
  const h = Buffer.from(JSON.stringify({ t: 'sample', id, name }), 'utf8');
  const out = Buffer.alloc(4 + h.length + buf.length);
  out.writeUInt32LE(h.length, 0);
  h.copy(out, 4);
  buf.copy(out, 4 + h.length);
  u.ws.send(out, { binary: true });
}

function sendSample(room, me, id) {
  const file = sampleFile(id);
  if (!file) return;
  fs.readFile(file, (err, buf) => {
    if (!err) {
      let name = id;
      try { name = fs.readFileSync(file + '.name', 'utf8'); } catch (_) {}
      sendSampleTo(me, id, buf, name);
      return;
    }
    const wait = room.sampleWait[id] || (room.sampleWait[id] = new Set());
    wait.add(me.id);
    broadcast(room, { t: 'sample_want', id }, me.id);
  });
}

function storeSample(room, me, hdr, buf) {
  const id = String(hdr.id || '');
  const file = sampleFile(id);
  if (!file || buf.length === 0 || buf.length > MAX_SAMPLE) return;
  const name = String(hdr.name || id).slice(0, 200);
  fs.mkdirSync(SAMPLE_DIR, { recursive: true });
  fs.writeFile(file, buf, err => {
    if (err) { log(`[${room.code}] sample ${id} : ${err.message}`); return; }
    fs.writeFile(file + '.name', name, () => {});
    log(`[${room.code}] sample « ${name} » reçu de ${me.name} (${Math.round(buf.length / 1024)} Ko)`);
    const wait = room.sampleWait[id];
    delete room.sampleWait[id];
    if (wait) for (const uid of wait) sendSampleTo(room.users.get(uid), id, buf, name);
  });
}
