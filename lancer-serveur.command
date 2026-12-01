#!/bin/zsh
# localHeart : lance le serveur de session + un tunnel internet (ngrok)
# Double-clique ce fichier (ou lance-le dans un terminal). Ctrl+C pour tout arrêter.

cd "$(dirname "$0")/server" || exit 1

if [ ! -d node_modules ]; then
  echo "Installation des dépendances du serveur…"
  npm install --silent || exit 1
fi

node server.js 8787 &
SERVER_PID=$!
trap 'kill $SERVER_PID $NGROK_PID 2>/dev/null; exit 0' INT TERM EXIT
sleep 1

if command -v ngrok >/dev/null 2>&1; then
  ngrok http 8787 --log stdout --log-format json > /tmp/localheart-ngrok.log 2>&1 &
  NGROK_PID=$!
  URL=""
  for i in {1..20}; do
    URL=$(grep -o '"url":"https://[^"]*' /tmp/localheart-ngrok.log | head -1 | cut -d'"' -f4)
    [ -n "$URL" ] && break
    sleep 0.5
  done
  echo ""
  echo "=============================================================="
  if [ -n "$URL" ]; then
    echo "  Serveur en ligne : ${URL/https:/wss:}"
    echo ""
    echo "  Dans localHeart : « Créer une room », puis envoie le code"
    echo "  à ton pote. Lui clique « Rejoindre » avec ce code."
  else
    echo "  ngrok n'a pas donné d'adresse (voir /tmp/localheart-ngrok.log)."
    echo "  En local seulement :  ws://localhost:8787"
  fi
  echo "=============================================================="
else
  echo "ngrok n'est pas installé : seul ce Mac peut se connecter (ws://localhost:8787)."
fi

echo ""
echo "Serveur en marche. Laisse cette fenêtre ouverte. Ctrl+C pour arrêter."
wait $SERVER_PID
