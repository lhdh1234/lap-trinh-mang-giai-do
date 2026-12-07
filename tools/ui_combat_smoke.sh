#!/usr/bin/env bash
# Phase 5 smoke test with two REAL terminal clients (tmux, Half Block renderer) against a live server with a short match:
# capture a castle with the hard quiz, mine, shop, build a defence, see it on the other client, get blocked by it, and reach
# the result screen. Quiz answers are brute-forced through the UI (no cheat commands exist). Needs tmux.
# Run from the project root: tools/ui_combat_smoke.sh   (Sixel is NOT exercised: tmux has no Sixel support.)
set -u
cd "$(dirname "$0")/.."
PORT=${PORT:-5597}; DB=build/ui-combat-$$.db; rm -f "$DB"
MATCH_MS=${MATCH_MS:-110000}
build/cq_server --port $PORT --pwhash-fast --db "$DB" --tick-ms 1000 --match-ms $MATCH_MS --move-cooldown-ms 0 >/dev/null 2>build/ui-combat-server.log &
SRV=$!
trap 'kill $SRV 2>/dev/null; tmux kill-session -t cqa 2>/dev/null; tmux kill-session -t cqb 2>/dev/null; rm -f "$DB"' EXIT
sleep 0.5
for s in cqa cqb; do tmux new-session -d -s $s -x 120 -y 40 "build/cq_term --port $PORT --renderer=halfblock"; done
k() { tmux send-keys -t "$1" "${@:2}"; }
w() { sleep "${1:-0.6}"; }
scr() { tmux capture-pane -p -t "$1"; }
show() { echo "=============== $1 ($2) ==============="; scr "$1" | sed 's/[▀▄█▌▐░▒▓]/ /g; s/[[:space:]]*$//' | grep -vE '^[│ ]*$'; }
has() { scr "$1" | grep -q "$2"; }
walk() { local s=$1 key=$2 n=$3; for i in $(seq "$n"); do k "$s" "$key"; w 0.12; done; w 0.5; }   # one step per round trip: keys during a pending move are dropped by design
# try the quiz until the Match Log shows $3 (wrong answers cost nothing and swap the question)
solve() {
  local s=$1 pre=$2 want=$3
  for n in $(seq 14); do for L in a b c d; do
    has "$s" "$want" && return 0
    k "$s" q; w 0.4; [ -n "$pre" ] && { k "$s" "$pre"; w 0.4; }
    if has "$s" "CÂU ĐỐ"; then k "$s" $L; w 0.5; else w 0.3; fi   # never type letters unless the quiz popup is open (A/D/B would move or open the bag)
  done; done
  has "$s" "$want"
}
FAIL=0; ok() { if "$@"; then echo "  [OK]   $*"; else echo "  [FAIL] $*"; FAIL=1; fi; }
w 1
k cqa Down; k cqa Enter; w; k cqa -l alice05; k cqa Enter; k cqa -l secret-pw; k cqa Enter; w 1.2
k cqb Down; k cqb Enter; w; k cqb -l bobby05; k cqb Enter; k cqb -l secret-pw; k cqb Enter; w 1.2
k cqa c; w; k cqa -l "Iron Keep"; k cqa Enter; w 1
k cqb Enter; w 1
k cqa t; w; k cqa 1; w; k cqa Escape; w; k cqb t; w; k cqb 2; w; k cqb Escape; w
k cqa r; w; k cqb r; w 1
k cqa Enter; w 3
# --- alice captures C1 (32,9), bob captures C2 (18,19) ---
walk cqa w 7
show cqa "alice on C1 (neutral): castle panel"
ok solve cqa "" "(đội bạn)"
walk cqb a 14; walk cqb s 3
ok solve cqb "" "(đội bạn)"
w 3
show cqa "alice: owns C1, gold ticking, flag/label colours"
show cqb "bob: owns C2; sees C1 owned by team 1"
ok has cqb "Đội 1 DEF 0"
# --- shop with no funds: items and prices come from the server ---
k cqa f; w
show cqa "alice: shop popup (7 items, real prices, affordability)"
ok has cqa "Fence"
ok has cqa "Cannon"
k cqa 1; w; ok has cqa "không đủ"
k cqa Escape; w
# --- alice mines wood and stone at M1 (12,6), then returns ---
walk cqa a 20; walk cqa w 3
ok solve cqa "1" "\[1\] Gỗ.*đã có quyền"
ok solve cqa "2" "\[2\] Đá.*đã có quyền"
walk cqa d 20; walk cqa s 3
for i in $(seq 40); do has cqa "Vàng" && break; w 0.5; done
w 9
k cqa f; w
show cqa "alice: shop after mining (affordable items marked)"
k cqa 1; w 1
k cqa Escape; w 0.3
k cqa b; w; k cqa 1; w
show cqa "alice: inventory popup, Fence selected"
k cqa Enter; w 1.5
show cqa "alice: Fence built on C1 (DEF 200 shown in the panel and label)"
ok has cqa "DEF 200"
show cqb "bob: sees C1 with the new defence"
ok has cqb "DEF 200"
# --- bob goes to C1 and is refused the quiz while the defence stands ---
walk cqb d 14; walk cqb w 10
k cqb q; w
show cqb "bob at C1: quiz blocked by the defence"
ok has cqb "phòng thủ"
# --- end of match: result screen ---
for i in $(seq 120); do has cqa "KẾT QUẢ" && break; sleep 1; done
w 1
show cqa "alice: result screen"
show cqb "bob: result screen"
ok has cqa "KẾT QUẢ"
ok has cqb "KẾT QUẢ"
echo; [ $FAIL = 0 ] && echo "SMOKE PASSED" || echo "SMOKE HAD FAILURES"
exit $FAIL
