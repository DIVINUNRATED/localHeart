#!/usr/bin/env bash
# Test de la mise à jour automatique avec un faux GitHub local.
# Usage : update.sh <lhtest> <paquet : localHeart-Mac.zip ou localHeart-Setup.exe> <version du paquet> [localHeart-update.exe]
set -u
LHT="$1"; PKG="$2"; VER="$3"; HELPER="${4:-}"
OUT="$(mktemp -d)"; WIN=0
if command -v cygpath >/dev/null; then WIN=1; OUT="$(cygpath -m "$OUT")"; HELPER="$(cygpath -am "$HELPER")"; fi
PORT=8796; FAIL=0; NAME="$(basename "$PKG")"
ok()  { if eval "$2"; then echo "OK     $1"; else echo "ECHEC  $1"; FAIL=1; fi; }
sha() { node -e 'console.log(require("crypto").createHash("sha256").update(require("fs").readFileSync(process.argv[1])).digest("hex"))' "$1"; }
manifest() { # version, sha
  echo "{\"version\":\"$1\",\"windows\":{\"file\":\"$NAME\",\"sha256\":\"$2\"},\"mac\":{\"file\":\"$NAME\",\"sha256\":\"$2\"}}" > "$OUT/www/version.json"
}
mkdir -p "$OUT/www/v$VER"; cp "$PKG" "$OUT/www/v$VER/$NAME"
# Comme GitHub : « latest » redirige vers le vrai fichier
node -e '
const fs=require("fs"),[root,port]=process.argv.slice(1);
require("http").createServer((q,r)=>{
  if(q.url.startsWith("/latest/")){r.writeHead(302,{Location:"http://127.0.0.1:"+port+q.url.slice(7)});return r.end();}
  fs.readFile(root+q.url,(e,d)=>{r.writeHead(e?404:200);r.end(d);});
}).listen(+port,"127.0.0.1");' "$OUT/www" $PORT & WEB=$!
trap 'kill $WEB 2>/dev/null' EXIT
sleep 1

if [ $WIN = 1 ]; then
  BUNDLE="C:/Program Files/Common Files/VST3/localHeart.vst3"
  MARK="$BUNDLE/Contents/x86_64-win/localHeart.vst3"
else
  BUNDLE="$OUT/Plug-Ins/VST3/localHeart.vst3"; MARK="$BUNDLE/Contents/MacOS/localHeart"
fi
old() { # remet un faux ancien plugin
  rm -rf "$OUT/work" "$BUNDLE"; mkdir -p "$(dirname "$MARK")"; echo ancien > "$MARK"
  [ $WIN = 1 ] || { rm -rf "$OUT/Plug-Ins/Components"; mkdir -p "$OUT/Plug-Ins/Components/localHeart.component/Contents"; }
}
isold() { [ "$(head -c 6 "$MARK" 2>/dev/null)" = ancien ]; }
isnew() { [ -f "$MARK" ] && ! isold; }
waitnew() { for _ in $(seq 1 90); do isnew && return 0; sleep 1; done; return 1; }
run() { "$LHT" --update-test "http://127.0.0.1:$PORT" --work "$OUT/work" --bundle "$BUNDLE" --helper "$HELPER" "$@" 2>&1 | tee "$OUT/log"; }
etat() { grep -q "^ETAT $1 " "$OUT/log"; }

GOOD="$(sha "$PKG")"; BAD="$(printf '0%.0s' $(seq 64))"

old; manifest "$VER" "$GOOD"; run --from "$VER"
ok "déjà à jour : rien à faire" 'etat 2 && isold'
manifest "$VER" "$BAD"; run --from 0.2.5; sleep 4
ok "fichier abîmé : refusé" 'etat 6 && isold'
manifest "../../x" "$GOOD"; run --from 0.2.5
ok "numéro de version invalide : refusé" 'etat 6 && isold'
manifest "$VER" "$GOOD"; run --from 0.2.5 --cancel; sleep 5
ok "mises à jour coupées : rien n est installé" 'etat 4 && isold'

old
run --from 0.2.5 --hold 6 & P=$!
sleep 5
ok "FL ouvert : le plugin n est pas touché" 'etat 4 && isold'
wait $P
ok "FL fermé : la nouvelle version est installée" 'waitnew'
if [ $WIN = 0 ]; then
  sleep 1
  ok "Mac : signature intacte, Audio Unit remplacé aussi" 'codesign --verify --strict "$BUNDLE" && [ -f "$OUT/Plug-Ins/Components/localHeart.component/Contents/MacOS/localHeart" ]'
  ok "Mac : bonne version" 'grep -q "<string>$VER</string>" "$BUNDLE/Contents/Info.plist"'
fi
[ $FAIL = 0 ] && echo "MISE A JOUR : tout est OK"
exit $FAIL
