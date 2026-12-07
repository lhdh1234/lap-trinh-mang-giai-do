#!/usr/bin/env bash
# Drives two real terminal clients (tmux) against a live server: register, login, create/join room, teams, ready,
# start, Battlefield. Prints the final screens. Needs tmux. Run from the project root: tools/ui_smoke.sh
set -u
cd "$(dirname "$0")/.."
PORT=${PORT:-5599}; DB=build/ui-smoke-$$.db; rm -f "$DB"
build/cq_server --port $PORT --pwhash-fast --db "$DB" >/dev/null 2>build/ui-smoke-server.log &
SRV=$!
trap 'kill $SRV 2>/dev/null; tmux kill-session -t cqa 2>/dev/null; tmux kill-session -t cqb 2>/dev/null; rm -f "$DB"' EXIT
sleep 0.5
for s in cqa cqb; do tmux new-session -d -s $s -x 110 -y 36 "build/cq_term --port $PORT --renderer=halfblock"; done
k() { tmux send-keys -t "$1" "${@:2}"; }
w() { sleep "${1:-0.6}"; }
show() { echo "=============== $1 ($2) ==============="; tmux capture-pane -p -t "$1" | sed 's/[[:space:]]*$//' | grep -vE '^s*$|^s*│s*│s*$'; }
register() { # session user
  k $1 -l "$2"; k $1 Enter; k $1 -l "secret-pw"; k $1 Enter; w 1.2; }
w 1
show cqa "main menu"
k cqa Down; k cqa Enter; w; register cqa alice01   # Register
k cqb Down; k cqb Enter; w; k cqb -l bobby01; k cqb Enter; k cqb -l "secret-pw"; k cqb Enter; w 1.2
show cqa "alice after register"
k cqa c; w; k cqa -l "Iron Keep"; k cqa Enter; w 1
show cqb "bob lobby sees the room"
k cqb Enter; w 1
show cqa "alice waiting room (bob joined)"
k cqa t; w; k cqa 1; w; k cqa Escape; w; k cqb t; w; k cqb 2; w; k cqb Escape; w
k cqa r; w; k cqb r; w 1
show cqb "bob ready"
k cqa Enter; w 3
show cqa "alice battlefield"
show cqb "bob battlefield"
