CC := gcc
BUILD := build

# ---- Phase 1: terminal UI ----
CFLAGS := -std=c11 -Wall -Wextra -Wpedantic -Werror -O2 -D_XOPEN_SOURCE=700 -D_DEFAULT_SOURCE -Iinclude
LDLIBS := -lncursesw -lpng
SOURCES := src/ui/main.c src/ui/state.c src/ui/mock_data.c src/ui/components.c src/ui/graphics.c src/ui/renderer.c src/ui/input.c src/ui/sixel.c src/ui/hires.c

# ---- Phase 2: network core ----
# libsodium + SQLite: system packages, or the headers fetched by tools/fetch_deps.sh into ./.deps (no root needed).
DEPINC := $(if $(wildcard .deps/usr/include/sodium.h),-I.deps/usr/include)
DEPLIB := $(if $(wildcard .deps/usr/include/sodium.h),-L.deps/usr/lib/x86_64-linux-gnu) -lsodium -lsqlite3
NETFLAGS := -std=c11 -Wall -Wextra -Wpedantic -Werror -O2 -g -D_GNU_SOURCE -Iinclude $(DEPINC) -pthread
COMMON := src/common/protocol.c src/common/netbuf.c src/common/netutil.c src/common/lobby_proto.c src/common/game_map.c src/common/game_proto.c src/common/items.c
SERVER_SRC := src/server/main.c src/server/supervisor.c src/server/worker.c src/server/ipc.c src/server/logger.c               src/server/lobby.c src/server/match.c src/server/accounts.c src/server/rooms.c src/server/game.c src/server/qbank.c $(COMMON)
CLIENT_SRC := src/client/demo_main.c src/client/netclient.c $(COMMON)
NETHDRS := $(wildcard include/conquest/*.h)
SAN_ASAN := -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined
SAN_TSAN := -fsanitize=thread -fno-omit-frame-pointer

.PHONY: all ui-demo server client cli stress test-protocol test-logger test-network test-rooms test-accounts test-lobby test-asan test-tsan clean
all: ui-demo server client stress term

ui-demo: $(BUILD)/ui_demo
$(BUILD)/ui_demo: $(SOURCES) include/conquest/ui.h include/conquest/graphics.h include/conquest/sixel.h include/conquest/hires.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(SOURCES) -o $@ $(LDLIBS)

server: $(BUILD)/cq_server
client: $(BUILD)/cq_client
stress: $(BUILD)/cq_stress
$(BUILD)/cq_server: $(SERVER_SRC) $(NETHDRS)
	@mkdir -p $(BUILD)
	$(CC) $(NETFLAGS) $(SERVER_SRC) -o $@ $(DEPLIB)
$(BUILD)/cq_client: $(CLIENT_SRC) $(NETHDRS)
	@mkdir -p $(BUILD)
	$(CC) $(NETFLAGS) $(CLIENT_SRC) -o $@
$(BUILD)/cq_stress: tests/stress.c src/client/netclient.c $(COMMON) $(NETHDRS)
	@mkdir -p $(BUILD)
	$(CC) $(NETFLAGS) tests/stress.c src/client/netclient.c $(COMMON) -o $@
$(BUILD)/test_protocol: tests/test_protocol.c $(COMMON) $(NETHDRS)
	@mkdir -p $(BUILD)
	$(CC) $(NETFLAGS) tests/test_protocol.c $(COMMON) -o $@
$(BUILD)/test_logger: tests/test_logger.c src/server/logger.c $(NETHDRS)
	@mkdir -p $(BUILD)
	$(CC) $(NETFLAGS) tests/test_logger.c src/server/logger.c -o $@
$(BUILD)/test_rooms: tests/test_rooms.c src/server/rooms.c $(COMMON) $(NETHDRS)
	@mkdir -p $(BUILD)
	$(CC) $(NETFLAGS) tests/test_rooms.c src/server/rooms.c $(COMMON) -o $@
$(BUILD)/test_accounts: tests/test_accounts.c src/server/accounts.c $(COMMON) $(NETHDRS)
	@mkdir -p $(BUILD)
	$(CC) $(NETFLAGS) tests/test_accounts.c src/server/accounts.c $(COMMON) -o $@ $(DEPLIB)
LOBBY_TEST_SRC := tests/test_lobby.c src/client/client_model.c src/client/netclient.c $(COMMON)
$(BUILD)/test_lobby: $(LOBBY_TEST_SRC) $(NETHDRS)
	@mkdir -p $(BUILD)
	$(CC) $(NETFLAGS) $(LOBBY_TEST_SRC) -o $@
# Phase 3 suite: room/team logic, accounts, then the lobby + match hand-off integration tests.
test-lobby: server $(BUILD)/test_rooms $(BUILD)/test_accounts $(BUILD)/test_lobby
	$(BUILD)/test_rooms
	$(BUILD)/test_accounts
	CQ_SERVER_BIN=$(BUILD)/cq_server $(BUILD)/test_lobby
test-rooms: $(BUILD)/test_rooms
	$(BUILD)/test_rooms
test-accounts: $(BUILD)/test_accounts
	$(BUILD)/test_accounts
$(BUILD)/test_network: tests/test_network.c src/client/netclient.c $(COMMON) $(NETHDRS)
	@mkdir -p $(BUILD)
	$(CC) $(NETFLAGS) tests/test_network.c src/client/netclient.c $(COMMON) -o $@

test-protocol: $(BUILD)/test_protocol
	$(BUILD)/test_protocol
test-logger: $(BUILD)/test_logger
	$(BUILD)/test_logger
# Full network suite: protocol + logger unit tests, then the server/worker integration tests.
test-network: server $(BUILD)/test_protocol $(BUILD)/test_logger $(BUILD)/test_network
	$(BUILD)/test_protocol
	$(BUILD)/test_logger
	CQ_SERVER_BIN=$(BUILD)/cq_server $(BUILD)/test_network

# Same tests under AddressSanitizer + UBSan (server and tests are rebuilt with the sanitizers).
test-asan:
	@mkdir -p $(BUILD)/asan
	$(CC) $(NETFLAGS) $(SAN_ASAN) $(SERVER_SRC) -o $(BUILD)/asan/cq_server $(DEPLIB)
	$(CC) $(NETFLAGS) $(SAN_ASAN) tests/test_protocol.c $(COMMON) -o $(BUILD)/asan/test_protocol
	$(CC) $(NETFLAGS) $(SAN_ASAN) tests/test_logger.c src/server/logger.c -o $(BUILD)/asan/test_logger
	$(CC) $(NETFLAGS) $(SAN_ASAN) tests/test_network.c src/client/netclient.c $(COMMON) -o $(BUILD)/asan/test_network
	$(BUILD)/asan/test_protocol
	$(BUILD)/asan/test_logger
	CQ_SERVER_BIN=$(BUILD)/asan/cq_server $(BUILD)/asan/test_network

# ThreadSanitizer: logger queue (producers vs consumer thread), then the whole server (worker logger thread after fork).
test-tsan: $(BUILD)/test_network
	@mkdir -p $(BUILD)/tsan
	$(CC) $(NETFLAGS) $(SAN_TSAN) tests/test_logger.c src/server/logger.c -o $(BUILD)/tsan/test_logger
	$(CC) $(NETFLAGS) $(SAN_TSAN) $(SERVER_SRC) -o $(BUILD)/tsan/cq_server $(DEPLIB)
	$(BUILD)/tsan/test_logger
	CQ_SERVER_BIN=$(BUILD)/tsan/cq_server $(BUILD)/test_network

clean:
	rm -rf $(BUILD)

# Phase 3 under sanitizers: server + lobby tests with ASan/UBSan, and the server alone with TSan.
test-lobby-asan:
	@mkdir -p $(BUILD)/asan
	$(CC) $(NETFLAGS) $(SAN_ASAN) $(SERVER_SRC) -o $(BUILD)/asan/cq_server $(DEPLIB)
	$(CC) $(NETFLAGS) $(SAN_ASAN) $(LOBBY_TEST_SRC) -o $(BUILD)/asan/test_lobby
	$(CC) $(NETFLAGS) $(SAN_ASAN) tests/test_rooms.c src/server/rooms.c $(COMMON) -o $(BUILD)/asan/test_rooms
	$(CC) $(NETFLAGS) $(SAN_ASAN) tests/test_accounts.c src/server/accounts.c $(COMMON) -o $(BUILD)/asan/test_accounts $(DEPLIB)
	$(BUILD)/asan/test_rooms
	$(BUILD)/asan/test_accounts
	CQ_SERVER_BIN=$(BUILD)/asan/cq_server $(BUILD)/asan/test_lobby
test-lobby-tsan: $(BUILD)/test_lobby
	@mkdir -p $(BUILD)/tsan
	$(CC) $(NETFLAGS) $(SAN_TSAN) $(SERVER_SRC) -o $(BUILD)/tsan/cq_server $(DEPLIB)
	CQ_SERVER_BIN=$(BUILD)/tsan/cq_server $(BUILD)/test_lobby
.PHONY: test-lobby-asan test-lobby-tsan

# ---- Phase 3: real client (Terminal UI over the network). `make ui-demo` stays the mock-only build. ----
UI_LIB := $(filter-out src/ui/main.c,$(SOURCES))
CLIENT_UI_SRC := src/client/ui_client.c src/client/client_model.c src/client/netclient.c $(COMMON) $(UI_LIB)
$(BUILD)/cq_term: $(CLIENT_UI_SRC) $(NETHDRS)
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -D_GNU_SOURCE $(CLIENT_UI_SRC) -o $@ $(LDLIBS)
term: $(BUILD)/cq_term
.PHONY: term

# ---- Phase 4: Game Engine ----
GAME_SRC := src/server/game.c src/server/qbank.c src/common/game_map.c src/common/game_proto.c
$(BUILD)/test_game: tests/test_game.c $(GAME_SRC) src/ui/mock_data.c $(COMMON) $(NETHDRS)
	@mkdir -p $(BUILD)
	$(CC) $(NETFLAGS) -D_XOPEN_SOURCE=700 tests/test_game.c src/server/game.c src/server/qbank.c src/ui/mock_data.c $(COMMON) -o $@

# ---- Phase 4: test suites (unit + integration over real TCP) ----
MATCH_TEST_SRC := tests/test_match.c src/server/qbank.c src/client/client_model.c src/client/netclient.c $(COMMON)
$(BUILD)/test_match: $(MATCH_TEST_SRC) tests/net_harness.h $(NETHDRS)
	@mkdir -p $(BUILD)
	$(CC) $(NETFLAGS) $(MATCH_TEST_SRC) -o $@
# Unit tests (game state, movement, bank, quiz, mining, tick, timer, codecs) + 2-client integration tests.
test-game: server $(BUILD)/test_game $(BUILD)/test_match
	$(BUILD)/test_game
	CQ_SERVER_BIN=$(BUILD)/cq_server $(BUILD)/test_match
test-game-asan:
	@mkdir -p $(BUILD)/asan
	$(CC) $(NETFLAGS) $(SAN_ASAN) $(SERVER_SRC) -o $(BUILD)/asan/cq_server $(DEPLIB)
	$(CC) $(NETFLAGS) $(SAN_ASAN) -D_XOPEN_SOURCE=700 tests/test_game.c src/server/game.c src/server/qbank.c src/ui/mock_data.c $(COMMON) -o $(BUILD)/asan/test_game
	$(CC) $(NETFLAGS) $(SAN_ASAN) $(MATCH_TEST_SRC) -o $(BUILD)/asan/test_match
	$(BUILD)/asan/test_game
	CQ_SERVER_BIN=$(BUILD)/asan/cq_server $(BUILD)/asan/test_match
test-game-tsan: $(BUILD)/test_match
	@mkdir -p $(BUILD)/tsan
	$(CC) $(NETFLAGS) $(SAN_TSAN) $(SERVER_SRC) -o $(BUILD)/tsan/cq_server $(DEPLIB)
	CQ_SERVER_BIN=$(BUILD)/tsan/cq_server $(BUILD)/test_match
.PHONY: test-game test-game-asan test-game-tsan

# ---- Phase 5: Castle & Combat ----
COMBAT_UNIT_SRC := tests/test_combat.c src/server/game.c src/server/qbank.c src/ui/mock_data.c $(COMMON)
$(BUILD)/test_combat: $(COMBAT_UNIT_SRC) $(NETHDRS)
	@mkdir -p $(BUILD)
	$(CC) $(NETFLAGS) -D_XOPEN_SOURCE=700 $(COMBAT_UNIT_SRC) -o $@
$(BUILD)/test_combat_net: tests/test_combat_net.c tests/net_harness.h src/server/qbank.c src/client/client_model.c src/client/netclient.c $(COMMON) $(NETHDRS)
	@mkdir -p $(BUILD)
	$(CC) $(NETFLAGS) tests/test_combat_net.c src/server/qbank.c src/client/client_model.c src/client/netclient.c $(COMMON) -o $@
# Unit (catalog, castle, gold, shop, defence, combat matrix, result) + integration over real TCP (>= 2 teams, accelerated clock).
test-combat: server $(BUILD)/test_combat $(BUILD)/test_combat_net
	$(BUILD)/test_combat
	CQ_SERVER_BIN=$(BUILD)/cq_server $(BUILD)/test_combat_net
test-combat-asan:
	@mkdir -p $(BUILD)/asan
	$(CC) $(NETFLAGS) $(SAN_ASAN) $(SERVER_SRC) -o $(BUILD)/asan/cq_server $(DEPLIB)
	$(CC) $(NETFLAGS) $(SAN_ASAN) -D_XOPEN_SOURCE=700 $(COMBAT_UNIT_SRC) -o $(BUILD)/asan/test_combat
	$(CC) $(NETFLAGS) $(SAN_ASAN) tests/test_combat_net.c src/server/qbank.c src/client/client_model.c src/client/netclient.c $(COMMON) -o $(BUILD)/asan/test_combat_net
	$(BUILD)/asan/test_combat
	CQ_SERVER_BIN=$(BUILD)/asan/cq_server $(BUILD)/asan/test_combat_net
test-combat-tsan: $(BUILD)/test_combat_net
	@mkdir -p $(BUILD)/tsan
	$(CC) $(NETFLAGS) $(SAN_TSAN) $(SERVER_SRC) -o $(BUILD)/tsan/cq_server $(DEPLIB)
	CQ_SERVER_BIN=$(BUILD)/tsan/cq_server $(BUILD)/test_combat_net
.PHONY: test-combat test-combat-asan test-combat-tsan
# Phase 5: off-screen check of the Sixel framebuffer (owner/defence change the image). Not a real-terminal test.
$(BUILD)/test_hires_castle: tests/test_hires_castle.c $(UI_LIB) $(NETHDRS)
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -Wno-error=stringop-truncation -D_GNU_SOURCE $(SAN_ASAN) tests/test_hires_castle.c $(UI_LIB) -o $@ $(LDLIBS)
test-hires: $(BUILD)/test_hires_castle
	$(BUILD)/test_hires_castle
.PHONY: test-hires

# ---- Phase 6: Multiplayer Synchronization ----
$(BUILD)/test_multiplayer: tests/test_multiplayer.c tests/net_harness.h src/server/qbank.c src/client/client_model.c src/client/netclient.c $(COMMON) $(NETHDRS)
	@mkdir -p $(BUILD)
	$(CC) $(NETFLAGS) tests/test_multiplayer.c src/server/qbank.c src/client/client_model.c src/client/netclient.c $(COMMON) -o $@
# 9 người / 3 đội, chat đội, đồng bộ phiên bản, resync, ngắt kết nối, lệnh quanh hạn trận, client chậm (TCP thật, đồng hồ tăng tốc).
test-multiplayer: server $(BUILD)/test_multiplayer
	CQ_SERVER_BIN=$(BUILD)/cq_server $(BUILD)/test_multiplayer
test-multiplayer-asan:
	@mkdir -p $(BUILD)/asan
	$(CC) $(NETFLAGS) $(SAN_ASAN) $(SERVER_SRC) -o $(BUILD)/asan/cq_server $(DEPLIB)
	$(CC) $(NETFLAGS) $(SAN_ASAN) tests/test_multiplayer.c src/server/qbank.c src/client/client_model.c src/client/netclient.c $(COMMON) -o $(BUILD)/asan/test_multiplayer
	CQ_SERVER_BIN=$(BUILD)/asan/cq_server $(BUILD)/asan/test_multiplayer
test-multiplayer-tsan: $(BUILD)/test_multiplayer
	@mkdir -p $(BUILD)/tsan
	$(CC) $(NETFLAGS) $(SAN_TSAN) $(SERVER_SRC) -o $(BUILD)/tsan/cq_server $(DEPLIB)
	CQ_SERVER_BIN=$(BUILD)/tsan/cq_server $(BUILD)/test_multiplayer
.PHONY: test-multiplayer test-multiplayer-asan test-multiplayer-tsan

# Stress GAMEPLAY (không phải Echo): các trận 3x3 song song, di chuyển liên tục; đo p50/p95/p99, CPU, RAM, fd, zombie.
$(BUILD)/stress_game: tests/stress_game.c tests/net_harness.h src/server/qbank.c src/client/client_model.c src/client/netclient.c $(COMMON) $(NETHDRS)
	@mkdir -p $(BUILD)
	$(CC) $(NETFLAGS) tests/stress_game.c src/server/qbank.c src/client/client_model.c src/client/netclient.c $(COMMON) -o $@
stress-game: server $(BUILD)/stress_game
	CQ_SERVER_BIN=$(BUILD)/cq_server $(BUILD)/stress_game $(STRESS_CLIENTS)
.PHONY: stress-game

# ---- Phase 7: bảo mật (header giả, payload fuzz, injection, phân quyền) trên server thật ----
$(BUILD)/test_security: tests/test_security.c tests/net_harness.h src/server/qbank.c src/client/client_model.c src/client/netclient.c $(COMMON) $(NETHDRS)
	@mkdir -p $(BUILD)
	$(CC) $(NETFLAGS) tests/test_security.c src/server/qbank.c src/client/client_model.c src/client/netclient.c $(COMMON) -o $@
test-security: server $(BUILD)/test_security
	CQ_SERVER_BIN=$(BUILD)/cq_server $(BUILD)/test_security
test-security-asan:
	@mkdir -p $(BUILD)/asan
	$(CC) $(NETFLAGS) $(SAN_ASAN) $(SERVER_SRC) -o $(BUILD)/asan/cq_server $(DEPLIB)
	$(CC) $(NETFLAGS) tests/test_security.c src/server/qbank.c src/client/client_model.c src/client/netclient.c $(COMMON) -o $(BUILD)/test_security
	CQ_SERVER_BIN=$(BUILD)/asan/cq_server $(BUILD)/test_security
.PHONY: test-security test-security-asan

# Toàn bộ test tự động không dùng sanitizer (bản sanitizer: các target *-asan / *-tsan). Mất vài phút.
test-all: test-network test-lobby test-game test-combat test-multiplayer test-security test-hires
.PHONY: test-all
