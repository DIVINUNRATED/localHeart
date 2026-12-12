#!/usr/bin/env bash
# Test automatique du réseau : deux serveurs sur cette machine, le plugin reconnaît le sien et lui parle en direct.
# Usage : net-room.sh <chemin de lhtest> <dossier du serveur>
set -u
LHT="$1"; SERVER_DIR="$2"
OUT="$(mktemp -d)"; command -v cygpath >/dev/null && OUT="$(cygpath -m "$OUT")"
PORT=8793; OTHER=8794
LH_DATA="$OUT/data1" node "$SERVER_DIR/server.js" $PORT > "$OUT/server1.log" 2>&1 &
ONE=$!
LH_DATA="$OUT/data2" node "$SERVER_DIR/server.js" $OTHER > "$OUT/server2.log" 2>&1 &
TWO=$!
trap 'kill $ONE $TWO 2>/dev/null' EXIT
sleep 2
LOCALHEART_LOCAL_PORT=$PORT LOCALHEART_SERVER="ws://localhost:$PORT" LOCALHEART_NAME=A "$LHT" --net-test "ws://localhost:$PORT" "ws://localhost:$OTHER"
CODE=$?
[ $CODE -ne 0 ] && { echo "--- serveur"; cat "$OUT/server1.log"; }
exit $CODE
