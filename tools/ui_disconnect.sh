#!/usr/bin/env bash
# UI must never hang: (1) server absent, (2) server killed while the player sits in the lobby.
set -u
cd "$(dirname "$0")/.."
PORT=${PORT:-5598}; DB=build/ui-disc-$$.db; rm -f "$DB"
trap 'kill $SRV 2>/dev/null; tmux kill-session -t cqd 2>/dev/null; rm -f "$DB"' EXIT
last() { tmux capture-pane -p -t cqd | sed "s/[[:space:]]*$//" | grep -v "^$" | grep -E "Disconnected|Cannot|did not|Welcome|LOBBY|MENU|INSTRUCTIONS|Escape|[Up|Esc]" | tail -${1:-5}; }
SRV=0
tmux new-session -d -s cqd -x 100 -y 30 "build/cq_term --port $PORT --renderer=halfblock"
sleep 1
echo "--- (1) no server: Login with valid input"
tmux send-keys -t cqd Enter; sleep .3; tmux send-keys -t cqd -l alice01; tmux send-keys -t cqd Enter; tmux send-keys -t cqd -l secret-pw; tmux send-keys -t cqd Enter; sleep 1.5
last 3
build/cq_server --port $PORT --pwhash-fast --db "$DB" >/dev/null 2>&1 & SRV=$!
sleep .5
echo "--- (2) server up: register, then kill -9 the server"
tmux send-keys -t cqd Down Enter; sleep .3; tmux send-keys -t cqd -l alice01; tmux send-keys -t cqd Enter; tmux send-keys -t cqd -l secret-pw; tmux send-keys -t cqd Enter; sleep 1.5
last 3
kill -9 $SRV; sleep 1.5
echo "--- after server death"
last 4
echo "--- still responsive? press Down, Enter (Game Instructions)"
tmux send-keys -t cqd Down Enter; sleep .5; last 3
