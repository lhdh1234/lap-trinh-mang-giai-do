#!/usr/bin/env bash
# Phase 4 smoke test with two REAL terminal clients (tmux, Half Block renderer) against a live server with a short match:
# register, room, two teams, start, walk alice to M1, answer a question, watch both screens. Needs tmux.
# Run from the project root: tools/ui_game_smoke.sh   (Sixel is NOT exercised here: tmux has no Sixel support.)
set -u
cd "$(dirname "$0")/.."
PORT=${PORT:-5598}; DB=build/ui-game-$$.db; rm -f "$DB"
build/cq_server --port $PORT --pwhash-fast --db "$DB" --tick-ms 2000 --match-ms 120000 --move-cooldown-ms 0 >/dev/null 2>build/ui-game-server.log &
SRV=$!
trap 'kill $SRV 2>/dev/null; tmux kill-session -t cqa 2>/dev/null; tmux kill-session -t cqb 2>/dev/null; rm -f "$DB"' EXIT
sleep 0.5
for s in cqa cqb; do tmux new-session -d -s $s -x 110 -y 36 "build/cq_term --port $PORT --renderer=halfblock"; done
k() { tmux send-keys -t "$1" "${@:2}"; }
w() { sleep "${1:-0.6}"; }
show() { echo "=============== $1 ($2) ==============="; tmux capture-pane -p -t "$1" | sed 's/[▀▄█▌▐░▒▓]/ /g; s/[[:space:]]*$//' | grep -vE '^[│ ]*$'; }
w 1
k cqa Down; k cqa Enter; w; k cqa -l alice01; k cqa Enter; k cqa -l secret-pw; k cqa Enter; w 1.2
k cqb Down; k cqb Enter; w; k cqb -l bobby01; k cqb Enter; k cqb -l secret-pw; k cqb Enter; w 1.2
k cqa c; w; k cqa -l "Iron Keep"; k cqa Enter; w 1
k cqb Enter; w 1
k cqa t; w; k cqa 1; w; k cqa Escape; w; k cqb t; w; k cqb 2; w; k cqb Escape; w
k cqa r; w; k cqb r; w 1
k cqa Enter; w 3
show cqb "bob: battlefield at start"
# alice: from (32,16) to M1 (12,6): 20 left, 10 up
for i in $(seq 20); do k cqa a; w 0.05; done
for i in $(seq 10); do k cqa w; w 0.05; done
w 1
show cqa "alice stands on M1"
k cqa q; w
show cqa "alice: resource picker"
k cqa 1; w
show cqa "alice: wood question"
k cqa a; w 1     # answer A (may be right or wrong: either result is shown in the Match Log)
show cqa "alice after answering (usually wrong: wrong answers cost nothing)"
# keep trying (new question each time) until the Match Log says the answer was right
for n in 1 2 3 4 5 6 7 8 9 10 11 12; do
  for L in 1 2 3 4; do
    if tmux capture-pane -p -t cqa | grep -q "Đúng!"; then break 2; fi
    k cqa q; w 0.3; k cqa 1; w 0.3; k cqa $L; w 0.4
  done
done
w 1
show cqa "alice after a correct answer: mining right shown in the side panel"
w 6
show cqb "bob: sees alice's right/resources pushed by the server (wood grows each tick)"
show cqa "alice: same totals"
k cqb b; w
show cqb "bob: inventory popup (not implemented)"
