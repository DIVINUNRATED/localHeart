#!/usr/bin/env bash
# Test automatique : A crée une room, B la rejoint avec le code.
# Vérifie que B reçoit les notes de A, produit du son, et qu'un mauvais code est refusé.
# Usage : two-users.sh <chemin de lhtest> <dossier du serveur>
set -u
LHT="$1"; SERVER_DIR="$2"
OUT="$(mktemp -d)"; HERE="$(cd "$(dirname "$0")" && pwd)"
PORT=8799

LH_DATA="$OUT/data" node "$SERVER_DIR/server.js" $PORT > "$OUT/server.log" 2>&1 &
SERVER_PID=$!
sleep 2

export LOCALHEART_SERVER="ws://127.0.0.1:$PORT"
LOCALHEART_NAME=A LOCALHEART_CREATE=CITEST "$LHT" --state "$HERE/stateA.json" --seconds 14 --add-note 72 --at 8 --out "$OUT/A.json" > "$OUT/A.txt" 2>&1 &
A_PID=$!
sleep 4
LOCALHEART_NAME=B LOCALHEART_JOIN=cit-est "$LHT" --state "$HERE/stateB.json" --seconds 8 --out "$OUT/B.json" > "$OUT/B.txt" 2>&1
LOCALHEART_NAME=C LOCALHEART_JOIN=ZZZZZZ "$LHT" --state "$HERE/stateB.json" --seconds 3 --out "$OUT/C.json" > "$OUT/C.txt" 2>&1
wait $A_PID
kill $SERVER_PID 2>/dev/null

echo "--- serveur"; cat "$OUT/server.log"
echo "--- A"; cat "$OUT/A.txt"
echo "--- B"; cat "$OUT/B.txt"

node -e '
const fs = require("fs");
const [dir] = process.argv.slice(1);
const notes = f => Object.values(JSON.parse(fs.readFileSync(dir + "/" + f)).track.notes).map(n => n.p).sort();
const loud = f => Number((fs.readFileSync(dir + "/" + f, "utf8").match(/blocs_avec_son=(\d+)/) || [0, 0])[1]);
const log = fs.readFileSync(dir + "/server.log", "utf8");
const checks = [
  ["B a rejoint la room avec le code",          /\+ B /.test(log)],
  ["B a reçu les 3 notes de A",                 notes("B.json").length >= 3],
  ["B produit du son (piano intégré)",          loud("B.txt") > 50],
  ["A a reçu la note ajoutée par lui-même (4)", notes("A.json").length === 4],
  ["un mauvais code est refusé",                !/\+ C /.test(log)],
];
let ok = true;
for (const [name, pass] of checks) { console.log((pass ? "OK   " : "ECHEC") + "  " + name); ok = ok && pass; }
process.exit(ok ? 0 : 1);
' "$OUT"
