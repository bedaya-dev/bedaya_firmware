#!/usr/bin/env bash
# Local Mosquitto for firmware development, reachable from the ESP32.
#
#   tool/broker.sh start   # listens on <this PC's LAN IP>:1883
#   tool/broker.sh stop
#   tool/broker.sh watch   # prints every message under bedaya/ (retained too)
#   tool/broker.sh logs
#
# bedaya_mqtt's tool/mosquitto.sh binds to 127.0.0.1 only (for its tests),
# so a board on Wi-Fi can't use it. This one binds to the LAN address,
# without a password: anyone on your local network can use it while it
# runs. Development only; stop it when you are done.
set -euo pipefail
NAME=bedaya-firmware-broker
DIR="$(cd "$(dirname "$0")" && pwd)"

lan_ip() { ip -4 route get 1.1.1.1 | awk '{for (i=1;i<NF;i++) if ($i=="src") print $(i+1)}'; }

case "${1:-}" in
  start)
    IP="$(lan_ip)"
    docker rm -f "$NAME" >/dev/null 2>&1 || true
    docker run -d --name "$NAME" -p "$IP:1883:1883" \
      -v "$DIR/mosquitto-lan.conf:/mosquitto/config/mosquitto.conf:ro" \
      eclipse-mosquitto:2 >/dev/null
    echo "Broker on $IP:1883 (container $NAME). Put this IP in secrets.h."
    ;;
  stop)  docker rm -f "$NAME" >/dev/null && echo "stopped" ;;
  watch) docker exec "$NAME" mosquitto_sub -v -t 'bedaya/#' ;;
  logs)  docker logs -f "$NAME" ;;
  *) echo "usage: $0 start|stop|watch|logs" >&2; exit 2 ;;
esac
