#!/usr/bin/env bash
# fleet.sh — startet/stoppt beliebig viele native Galaxie-Instanzen.
# Jede Instanz = eine "Galaxie" mit eigenem Seed, Port und Spielstand.
# Nutzung:
#   ./fleet.sh start N [broker] [scale]   N Instanzen starten (Ports 8080..)
#   ./fleet.sh stop                       alle stoppen
#   ./fleet.sh status                     laufende Instanzen zeigen
#   ./fleet.sh add  <seed-hex> [broker]   eine weitere Galaxie hinzufügen
set -euo pipefail
cd "$(dirname "$0")"

BASE_PORT=8080
RUN_DIR="./run"
BIN="./universe"
BROKER_DEFAULT="localhost:1883"

mkdir -p "$RUN_DIR"

build_if_needed(){ [ -x "$BIN" ] || make; }

start_one(){
  local port="$1" seed="$2" broker="$3" scale="$4"
  local dir="$RUN_DIR/galaxy_$port"; mkdir -p "$dir"
  echo "$seed" > "$dir/seed"
  setsid nohup "$BIN" "$port" "$seed" "$dir" "$broker" "$scale" \
    > "$dir/log.txt" 2>&1 < /dev/null &
  echo "$!" > "$dir/pid"
  echo "  Sonnensystem seed=$seed  port=$port  scale=${scale}x  -> http://localhost:$port"
}

case "${1:-}" in
  start)
    build_if_needed
    N="${2:-3}"; BROKER="${3:-$BROKER_DEFAULT}"; SCALE="${4:-1}"
    echo "Starte $N Sonnensysteme (Broker: $BROKER, Tempo: ${SCALE}x)"
    for i in $(seq 0 $((N-1))); do
      port=$((BASE_PORT+i))
      # deterministischer, aber je Instanz verschiedener Seed
      seed=$(printf '%08x' $(( (0xA4CF0000 + i*0x9E37 + 0x1111) & 0xFFFFFFFF )))
      start_one "$port" "$seed" "$BROKER" "$SCALE"
      sleep 0.2
    done ;;
  add)
    build_if_needed
    SEED="${2:?seed-hex angeben}"; BROKER="${3:-$BROKER_DEFAULT}"
    # nächsten freien Port suchen
    port=$BASE_PORT; while [ -e "$RUN_DIR/galaxy_$port/pid" ] && kill -0 "$(cat "$RUN_DIR/galaxy_$port/pid")" 2>/dev/null; do port=$((port+1)); done
    start_one "$port" "$SEED" "$BROKER" "1" ;;
  stop)
    echo "Stoppe alle Instanzen…"
    for p in "$RUN_DIR"/galaxy_*/pid; do
      [ -e "$p" ] || continue
      kill "$(cat "$p")" 2>/dev/null && echo "  gestoppt: $(dirname "$p")" || true
      rm -f "$p"
    done ;;
  status)
    printf "%-8s %-12s %-8s %s\n" PORT SEED STATUS URL
    for d in "$RUN_DIR"/galaxy_*/; do
      [ -e "$d/pid" ] || continue
      port="${d##*galaxy_}"; port="${port%/}"
      pid="$(cat "$d/pid")"
      if kill -0 "$pid" 2>/dev/null; then st="läuft"; else st="tot"; fi
      seed="$(cat "$d/seed" 2>/dev/null || echo '?')"
      printf "%-8s %-12s %-8s http://localhost:%s\n" "$port" "${seed:-?}" "$st" "$port"
    done ;;
  *)
    echo "Nutzung: $0 {start N [broker] [scale]|add <seed> [broker]|stop|status}"; exit 1 ;;
esac
