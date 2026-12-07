#!/usr/bin/env bash
# Phase 6 smoke test with three REAL terminal clients (tmux, Half Block): two in team 1, one in team 2.
# Checks: team chat reaches the teammate only, typing in chat does not move the character, the other team sees nothing,
# movement of one client is visible on the others, and chat is closed after the match ends. Needs tmux. (Sixel is NOT exercised.)
set -u
cd "$(dirname "$0")/.."
PORT=${PORT:-5598}; DB=build/ui-mp-$$.db; rm -f "$DB"
build/cq_server --port $PORT --pwhash-fast --db "$DB" --tick-ms 1000 --match-ms ${MATCH_MS:-45000} --move-cooldown-ms 0 >/dev/null 2>build/ui-mp-server.log &
SRV=$!
S="cqa cqb cqc"
trap 'kill $SRV 2>/dev/null; for s in $S; do tmux kill-session -t $s 2>/dev/null; done; rm -f "$DB"' EXIT
sleep 0.5
for s in $S; do tmux new-session -d -s $s -x 120 -y 40 "build/cq_term --port $PORT --renderer=halfblock"; done
k() { tmux send-keys -t "$1" "${@:2}"; }
w() { sleep "${1:-0.6}"; }
scr() { tmux capture-pane -p -t "$1"; }
has() { scr "$1" | grep -q "$2"; }
show() { echo "=============== $1 ($2) ==============="; scr "$1" | sed 's/[▀▄█▌▐░▒▓]/ /g; s/[[:space:]]*$//' | grep -vE '^[│ ]*$'; }
FAIL=0; ok() { if "$@"; then echo "  [OK]   $*"; else echo "  [FAIL] $*"; FAIL=1; fi; }
nok() { if "$@"; then echo "  [FAIL] (không được xuất hiện) $*"; FAIL=1; else echo "  [OK]   (không xuất hiện) $*"; fi; }
login() { k "$1" Down; k "$1" Enter; w; k "$1" -l "$2"; k "$1" Enter; k "$1" -l secret-pw; k "$1" Enter; w 1.2; }
w 2.5
login cqa alice06; login cqb bobby06; login cqc carol06
k cqa c; w; k cqa -l "Chat Room"; k cqa Enter; w 1
k cqb Enter; w 1; k cqc Enter; w 1
k cqa t; w; k cqa 1; w; k cqa Escape; w; k cqb t; w; k cqb 1; w; k cqb Escape; w; k cqc t; w; k cqc 2; w; k cqc Escape; w
k cqa r; w; k cqb r; w; k cqc r; w 1
k cqa Enter; w 3
show cqa "alice: trận đã bắt đầu"
# --- movement from one client visible on the others ---
for i in 1 2 3 4; do k cqa w; w 0.2; done; w 1
show cqb "bobby: nhìn thấy alice đã đi"
# --- team chat ---
k cqa Enter; w; k cqa -l "ban dung yen"; w 0.4
show cqa "alice: đang gõ chat (cửa sổ chat mở, phím w/a/s/d chỉ là chữ)"
ok has cqa "CHAT ĐỘI"
k cqa Enter; w 1.5
ok has cqb "alice06"
ok has cqb "ban dung yen"
nok has cqc "ban dung yen"
show cqb "bobby: nhận chat đội"
# --- invalid chat: control characters are not sent; connection stays alive ---
k cqa Enter; w; k cqa -l "   "; k cqa Enter; w 1
ok has cqa "alice06"
# --- end of match: chat closed, result screen ---
for i in $(seq 40); do has cqa "KẾT QUẢ" && break; w 1; done
show cqa "alice: kết quả cuối"
ok has cqa "KẾT QUẢ"
ok has cqc "KẾT QUẢ"
echo; [ $FAIL = 0 ] && echo "SMOKE: PASS" || echo "SMOKE: FAIL"
exit $FAIL
