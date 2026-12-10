#!/usr/bin/env bash
# Test automatique à plusieurs : écoute en direct et Lock in.
# Usage : live-lock.sh <chemin de lhtest> <dossier du serveur> [plugin instrument à utiliser pour le test « plugin absent »]
set -u
LHT="$1"; SERVER_DIR="$2"; PLUGIN="${3:-}"
OUT="$(mktemp -d)"; command -v cygpath >/dev/null && OUT="$(cygpath -m "$OUT")"   # Windows : chemin lisible par lhtest et node
HERE="$(cd "$(dirname "$0")" && pwd)"
PORT=8798
LH_DATA="$OUT/data" node "$SERVER_DIR/server.js" $PORT > "$OUT/server.log" 2>&1 &
SERVER_PID=$!
trap 'kill $SERVER_PID 2>/dev/null' EXIT
sleep 2
export LOCALHEART_SERVER="ws://127.0.0.1:$PORT"
run() { # nom, room (create:X / join:X), live, arguments…
  local name=$1 room=$2 live=$3; shift 3
  local key=LOCALHEART_JOIN; [ "${room%%:*}" = create ] && key=LOCALHEART_CREATE
  env "$key=${room#*:}" LOCALHEART_NAME="$name" LOCALHEART_LIVE="$live" "$LHT" "$@" > "$OUT/$name.txt" 2>&1
}

# 1) Écoute en direct. A essaie une note à 7 s puis lance la lecture de 10 à 13 s. B écoute, C non. B et C sont à l'arrêt.
run A create:LIVEAB 0 --state "$HERE/stateA.json" --stopped --seconds 17 --do "7 hit 72" --do "10 play" --do "13 stop" & P1=$!
sleep 3
run B join:LIVEAB 1 --stopped --seconds 13 --out "$OUT/B.json" & P2=$!
run C join:LIVEAB 0 --stopped --seconds 13 & P3=$!
wait $P1 $P2 $P3

# 2) Lock in. D et E partagent une piste. E s'isole, chacun ajoute une note, puis E partage. F s'isole aussi mais jette son travail.
run D create:LOCKDE 0 --state "$HERE/stateA.json" --stopped --seconds 18 --do "8 note 80" --do "8.5 del n1" --do "10 dump $OUT/D-mid.json" --out "$OUT/D.json" & P1=$!
sleep 3
run E join:LOCKDE 0 --stopped --seconds 13 --do "2 open Lead" --do "3 lock" --do "4 note 81" --do "7 dump $OUT/E-mid.json" --do "9 share" --out "$OUT/E.json" & P2=$!
run F join:LOCKDE 0 --stopped --seconds 13 --do "2 open Lead" --do "3 lock" --do "4 note 82" --do "7 dump $OUT/F-mid.json" --do "9 discard" --out "$OUT/F.json" & P3=$!
wait $P1 $P2 $P3

# 3) Plugin absent : G a l'instrument, H non. H doit entendre le vrai son des notes essayées, et la lecture.
if [ -n "$PLUGIN" ]; then
  run G create:MISSGH 0 --state "$HERE/stateA.json" --instrument "$PLUGIN" --stopped --seconds 20 --do "9 hit 72" --do "9.3 hit 76" --do "14 play" --do "17 stop" &
  GP=$!
  sleep 3
  LOCALHEART_NO_PLUGINS=1 run H join:MISSGH 1 --stopped --seconds 16 --do "2 open Lead" --out "$OUT/H.json"
  wait $GP
  # … et en Lock in, H2 entend ses propres notes avec le son de G2 (qui, lui, ne les voit pas)
  run G2 create:PRIVGH 0 --state "$HERE/stateA.json" --instrument "$PLUGIN" --stopped --seconds 18 --do "16 dump $OUT/G2.json" &
  GP=$!
  sleep 3
  LOCALHEART_NO_PLUGINS=1 run H2 join:PRIVGH 1 --stopped --seconds 14 --do "2 open Lead" --do "4 lock" --do "5 del n1" --do "5 del n2" --do "5 del n3" --do "9 play" --do "11 stop" --out "$OUT/H2.json"
  wait $GP
  # … et en mode Song : H3 pose le pattern 1 à la mesure 3 de la playlist et joue le morceau, avec le son de G3
  run G3 create:SONGGH 0 --state "$HERE/stateA.json" --instrument "$PLUGIN" --stopped --seconds 20 &
  GP=$!
  sleep 3
  LOCALHEART_NO_PLUGINS=1 run H3 join:SONGGH 1 --stopped --seconds 16 --do "2 open Lead" --do "3 clip 8" --do "3.5 song" --do "8 play" --do "14 stop" --out "$OUT/H3.json"
  wait $GP
fi
kill $SERVER_PID 2>/dev/null

echo "--- serveur"; cat "$OUT/server.log"
for f in "$OUT"/*.txt; do echo "--- $(basename "$f")"; cat "$f"; done

node -e '
const fs = require("fs");
const [dir, plugin] = process.argv.slice(1);
const read = f => fs.readFileSync(dir + "/" + f, "utf8");
const lead = f => { const s = JSON.parse(read(f)); return [s.track, ...(s.others || [])].find(t => t.id === "Lead") || { notes: {} }; };
const has = (f, id) => id in lead(f).notes;
const levels = f => (read(f).match(/niveaux=(.*)/) || [0, ""])[1].trim().split(/\s+/).map(Number);
// périodes avec du son, en secondes
const spans = f => { const l = levels(f), out = []; l.forEach((v, i) => { if (v < 0.003) return; const last = out[out.length - 1]; if (last && last[1] >= i / 2 - 0.51) last[1] = i / 2 + 0.5; else out.push([i / 2, i / 2 + 0.5]); }); return out; };
const log = read("server.log");
const b = spans("B.txt"), checks = [
  ["écoute : B entend la note essayée puis la lecture de A " + JSON.stringify(b), b.length === 2 && b[0][0] >= 3 && b[0][0] <= 5.5 && b[1][0] >= 6 && b[1][0] <= 8.5 && b[1][1] - b[1][0] >= 2.5 && b[1][1] <= 12],
  ["écoute coupée : C n a rien entendu", spans("C.txt").length === 0],
  ["Lock in : E garde sa note pour lui", has("E-mid.json", "t81") && !has("D-mid.json", "t81")],
  ["Lock in : E ne voit pas les modifs de D", !has("E-mid.json", "t80") && has("E-mid.json", "n1")],
  ["retour : D reçoit la note de E, E reçoit celles de D", has("D.json", "t81") && has("E.json", "t80") && has("E.json", "t81") && has("D.json", "t80")],
  ["retour : la note effacée par D l est aussi chez E", !has("E.json", "n1") && !has("D.json", "n1")],
  ["jeter : la note de F a disparu partout, il a celles des autres", has("F-mid.json", "t82") && !has("F.json", "t82") && !has("D.json", "t82") && has("F.json", "t80") && !has("F.json", "n1")],
];
if (plugin) {
  const h = spans("H.txt");
  checks.push(["plugin absent : H entend les notes puis la lecture " + JSON.stringify(h), h.length >= 2]);
  checks.push(["plugin absent : c est le vrai son (envoyé en direct par G)", /son en direct « Lead » G -> H/.test(log)]);
  // lecture lancée à 8 s, clip au temps 8 (= 4 s plus tard, à 120 BPM) : le son arrive à 12 s, presque rien avant
  const l3 = levels("H3.txt"), peak = (a, b) => Math.max(0, ...l3.slice(a * 2, b * 2));
  checks.push(["plugin absent, mode Song : H3 entend le son de G3 quand le clip arrive (mesure 3), pas avant " + peak(8, 11.5).toFixed(4) + " / " + peak(12, 14).toFixed(4),
               peak(12, 14) > 0.02 && peak(8, 11.5) < 0.2 * peak(12, 14) && /\[SONGGH\] son rendu « Lead » G3 -> H3/.test(log)]);
  checks.push(["plugin absent + Lock in : G2 recalcule le son des notes privées de H2", (log.match(/\[PRIVGH\] son rendu/g) || []).length >= 2 && spans("H2.txt").length === 0 && has("G2.json", "n1")]);
}
let ok = true;
for (const [name, pass] of checks) { console.log((pass ? "OK   " : "ECHEC") + "  " + name); ok = ok && pass; }
process.exit(ok ? 0 : 1);
' "$OUT" "$PLUGIN"
