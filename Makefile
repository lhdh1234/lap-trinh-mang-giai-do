CC := gcc
BUILD := build

# ---- Phase 1: terminal UI ----
CFLAGS := -std=c11 -Wall -Wextra -Wpedantic -Werror -O2 -D_XOPEN_SOURCE=700 -D_DEFAULT_SOURCE -Iinclude
LDLIBS := -lncursesw -lpng
SOURCES := src/ui/main.c src/ui/state.c src/ui/mock_data.c src/ui/components.c src/ui/graphics.c src/ui/renderer.c src/ui/input.c src/ui/sixel.c src/ui/hires.c

# ---- Phase 2: network core ----
NETFLAGS := -std=c11 -Wall -Wextra -Wpedantic -Werror -O2 -g -D_GNU_SOURCE -Iinclude -pthread
COMMON := src/common/protocol.c src/common/netbuf.c src/common/netutil.c
SERVER_SRC := src/server/main.c src/server/supervisor.c src/server/worker.c src/server/ipc.c src/server/logger.c $(COMMON)
CLIENT_SRC := src/client/demo_main.c src/client/netclient.c $(COMMON)
NETHDRS := $(wildcard include/conquest/*.h)
SAN_ASAN := -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined
SAN_TSAN := -fsanitize=thread -fno-omit-frame-pointer

.PHONY: all ui-demo server client stress test-protocol test-logger test-network test-asan test-tsan clean
all: ui-demo server client stress

ui-demo: $(BUILD)/ui_demo
$(BUILD)/ui_demo: $(SOURCES) include/conquest/ui.h include/conquest/graphics.h include/conquest/sixel.h include/conquest/hires.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(SOURCES) -o $@ $(LDLIBS)

server: $(BUILD)/cq_server
client: $(BUILD)/cq_client
stress: $(BUILD)/cq_stress
$(BUILD)/cq_server: $(SERVER_SRC) $(NETHDRS)
	@mkdir -p $(BUILD)
	$(CC) $(NETFLAGS) $(SERVER_SRC) -o $@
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
	$(CC) $(NETFLAGS) $(SAN_ASAN) $(SERVER_SRC) -o $(BUILD)/asan/cq_server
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
	$(CC) $(NETFLAGS) $(SAN_TSAN) $(SERVER_SRC) -o $(BUILD)/tsan/cq_server
	$(BUILD)/tsan/test_logger
	CQ_SERVER_BIN=$(BUILD)/tsan/cq_server $(BUILD)/test_network

clean:
	rm -rf $(BUILD)
