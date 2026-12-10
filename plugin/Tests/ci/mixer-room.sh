#!/usr/bin/env bash
# Test automatique à plusieurs : mixer et samples partagés par la room.
#  A crée la room, ajoute un insert, y envoie la piste Lead, y met LH Filtre (réglé à 150 Hz),
#    puis crée une piste sampler avec un son à lui (envoyé au serveur).
#  B est là pendant ce temps : il doit tout recevoir (effet chargé chez lui, réglage, routage, sample),
#    entendre le son, et son fader de l'insert doit revenir chez A.
#  C arrive après le départ de A : il doit retrouver le mixer et le sample (gardés par le serveur).
# Usage : mixer-room.sh <chemin de lhtest> <dossier du serveur>
set -u
LHT="$1"; SERVER_DIR="$2"
OUT="$(mktemp -d)"; command -v cygpath >/dev/null && OUT="$(cygpath -m "$OUT")"
HERE="$(cd "$(dirname "$0")" && pwd)"
PORT=8797
LH_DATA="$OUT/data" node "$SERVER_DIR/server.js" $PORT > "$OUT/server.log" 2>&1 &
SERVER_PID=$!
trap 'kill $SERVER_PID 2>/dev/null' EXIT
sleep 2
export LOCALHEART_SERVER="ws://127.0.0.1:$PORT"

# Un son de 0,3 s (la 440 Hz) que seul A possède
node -e '
const sr = 44100, n = Math.floor(sr * 0.3), b = Buffer.alloc(44 + n * 2);
b.write("RIFF", 0); b.writeUInt32LE(36 + n * 2, 4); b.write("WAVE", 8); b.write("fmt ", 12);
b.writeUInt32LE(16, 16); b.writeUInt16LE(1, 20); b.writeUInt16LE(1, 22); b.writeUInt32LE(sr, 24);
b.writeUInt32LE(sr * 2, 28); b.writeUInt16LE(2, 32); b.writeUInt16LE(16, 34); b.write("data", 36); b.writeUInt32LE(n * 2, 40);
for (let i = 0; i < n; i++) b.writeInt16LE(Math.round(16000 * Math.sin(2 * Math.PI * 440 * i / sr) * Math.exp(-4 * i / sr)), 44 + i * 2);
require("fs").writeFileSync(process.argv[1], b);
' "$OUT/kick.wav"

run() { # nom, room (create:X / join:X), arguments…
  local name=$1 room=$2; shift 2
  local key=LOCALHEART_JOIN; [ "${room%%:*}" = create ] && key=LOCALHEART_CREATE
  env "$key=${room#*:}" LOCALHEART_NAME="$name" LOCALHEART_SAMPLES="$OUT/samples-$name" LOCALHEART_UI_SETTINGS="$OUT/ui-$name.settings" \
      "$LHT" "$@" > "$OUT/$name.txt" 2>&1
}

run A create:MIXAB --state "$HERE/stateA.json" --stopped --seconds 15 \
    --do "4 insert" --do "4.5 route Lead 1" --do "5 fx 1 0 filter" --do "6 fxparam 1 0 cut 150" --do "7 sample $OUT/kick.wav" \
    --out "$OUT/A.json" & PA=$!
sleep 2
run B join:MIXAB --stopped --seconds 15 --do "9 mixvol 1 0.3" --do "10 play" --do "13 stop" --out "$OUT/B.json" & PB=$!
wait $PA
sleep 1
run C join:MIXAB --stopped --seconds 9 --do "4 play" --do "7 stop" --out "$OUT/C.json"
wait $PB
kill $SERVER_PID 2>/dev/null

echo "--- serveur"; cat "$OUT/server.log"
for f in "$OUT"/*.txt; do echo "--- $(basename "$f")"; cat "$f"; done

node -e '
const fs = require("fs");
const [dir] = process.argv.slice(1);
const txt = f => fs.readFileSync(dir + "/" + f, "utf8");
const json = f => JSON.parse(fs.readFileSync(dir + "/" + f, "utf8"));
const loud = f => Number((txt(f).match(/blocs_avec_son=(\d+)/) || [0, 0])[1]);
const cutOf = f => { // réglage « cut » de LH Filtre, tel que l effet charge chez ce participant l a
  const m = txt(f).match(/fxparam 1 0 .*cut=([0-9.]+)/);
  return m ? Number(m[1]) : -1;
};
const volOf = f => (((json(f).mixer || {})["1"]) || {}).vol;
const samples = fs.existsSync(dir + "/data/samples") ? fs.readdirSync(dir + "/data/samples").filter(x => !x.endsWith(".name")) : [];
const checks = [
  ["A : insert 1 cree, LH Filtre charge, piste sampler creee", /insert=1/.test(txt("A.txt")) && /fx filter ok/.test(txt("A.txt")) && /sample_track=kick/.test(txt("A.txt"))],
  ["le serveur garde le sample de A",                           samples.length === 1],
  ["B : insert 1 avec LH Filtre charge chez lui",              /mixer_insert=1 .*fx=LH_Filtre:local/.test(txt("B.txt"))],
  ["B : la piste Lead va dans l insert 1",                     /route Lead=1/.test(txt("B.txt"))],
  ["B : reglage du filtre recu (150 Hz)",                      Math.abs(cutOf("B.txt") - 150) < 1],
  ["C : reglage du filtre retrouve (150 Hz)",                  Math.abs(cutOf("C.txt") - 150) < 1],
  ["B : sample recu et decode",                                /sample kick fichier=1 decode=1/.test(txt("B.txt"))],
  ["B : on entend la lecture",                                 loud("B.txt") > 50],
  ["A : le fader de l insert bouge par B arrive chez A (0.3)",  Math.abs(volOf("A.json") - 0.3) < 0.01],
  ["C (arrive apres A) : mixer retrouve, effet charge",        /mixer_insert=1 vol=0.3 fx=LH_Filtre:local/.test(txt("C.txt"))],
  ["C : sample retrouve sur le serveur et decode",             /sample kick fichier=1 decode=1/.test(txt("C.txt"))],
  ["C : on entend la lecture",                                 loud("C.txt") > 30],
];
let ok = true;
for (const [name, pass] of checks) { console.log((pass ? "OK   " : "ECHEC") + "  " + name); ok = ok && pass; }
process.exit(ok ? 0 : 1);
' "$OUT"
