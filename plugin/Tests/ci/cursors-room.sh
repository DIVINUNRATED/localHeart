#!/usr/bin/env bash
# Test automatique à deux : la souris de l'autre est visible dans toutes les fenêtres.
# Usage : cursors-room.sh <chemin de lhtest> <dossier du serveur>
set -u
LHT="$1"; SERVER_DIR="$2"
OUT="$(mktemp -d)"; command -v cygpath >/dev/null && OUT="$(cygpath -m "$OUT")"
HERE="$(cd "$(dirname "$0")" && pwd)"
PORT=8795
LH_DATA="$OUT/data" node "$SERVER_DIR/server.js" $PORT > "$OUT/server.log" 2>&1 &
SERVER_PID=$!
PEER_PID=
trap 'kill $SERVER_PID $PEER_PID 2>/dev/null' EXIT
sleep 2
node "$HERE/mirror-peer.js" "$SERVER_DIR" "ws://127.0.0.1:$PORT" CURSOR > "$OUT/peer.log" 2>&1 &
PEER_PID=$!
LOCALHEART_SERVER="ws://127.0.0.1:$PORT" LOCALHEART_NAME=A LOCALHEART_CREATE=CURSOR "$LHT" --cursor-test
CODE=$?
[ $CODE -ne 0 ] && { echo "--- serveur"; cat "$OUT/server.log"; echo "--- miroir"; cat "$OUT/peer.log"; }
exit $CODE
