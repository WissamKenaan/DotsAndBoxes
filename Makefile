# Makefile - Dots and Boxes (CMPS 241, Sprints 1-3)
#
#   make            build the game  -> ./dotsboxes
#   make run        build and start the game
#   make test       build and run unit tests (board + bot + network) + scripted full-game tests
#   make test-game  check 107 end-to-end game scenarios (requires Python 3)
#   make valgrind   run a full scripted game under Valgrind
#   make drd        check the network threads for data races (Valgrind DRD, works on Alpine)
#   make drd-demo   show DRD catching a race in a deliberately wrong program
#   make helgrind   same check with Valgrind Helgrind (glibc only: crashes on Alpine/musl)
#   make install    copy the game to /usr/local/bin (run as root)
#   make clean      remove all build output

CC      = cc
PYTHON  ?= python3
# -g     : debug symbols for GDB and readable Valgrind reports
# -O0    : no optimisation, so GDB shows every variable and line in order
# -MMD -MP : generate .d files so editing a .h rebuilds the right .c files
# -pthread : POSIX threads (Sprint 3 receiver thread, mutex, condition variable)
CFLAGS  = -std=c99 -Wall -Wextra -pedantic -g -O0 -Iinclude -MMD -MP -pthread
LDFLAGS = -pthread

TARGET    = dotsboxes
TEST_BIN  = test_board
BOT_TEST_BIN = test_bot
NET_TEST_BIN = test_net
RACE_DEMO_BIN = race_demo
BUILD_DIR = build
PREFIX    = /usr/local

# Every .c file in src/ except main.c is shared by the game and the tests.
LIB_SRCS  = src/board.c src/display.c src/input.c src/game.c src/bot.c src/net.c
LIB_OBJS  = $(LIB_SRCS:src/%.c=$(BUILD_DIR)/%.o)
MAIN_OBJ  = $(BUILD_DIR)/main.o
TEST_OBJ  = $(BUILD_DIR)/test_board.o
BOT_TEST_OBJ = $(BUILD_DIR)/test_bot.o
NET_TEST_OBJ = $(BUILD_DIR)/test_net.o
DEPS      = $(LIB_OBJS:.o=.d) $(MAIN_OBJ:.o=.d) $(TEST_OBJ:.o=.d) $(BOT_TEST_OBJ:.o=.d) $(NET_TEST_OBJ:.o=.d)

VALGRIND_FLAGS = --leak-check=full --show-leak-kinds=all \
                 --track-origins=yes --error-exitcode=1

.PHONY: all run test test-game test-network test-replay valgrind drd drd-demo helgrind install clean

all: $(TARGET)

$(TARGET): $(LIB_OBJS) $(MAIN_OBJ)
	$(CC) $(LDFLAGS) -o $@ $^

$(TEST_BIN): $(LIB_OBJS) $(TEST_OBJ)
	$(CC) $(LDFLAGS) -o $@ $^

$(BOT_TEST_BIN): $(LIB_OBJS) $(BOT_TEST_OBJ)
	$(CC) $(LDFLAGS) -o $@ $^

$(NET_TEST_BIN): $(LIB_OBJS) $(NET_TEST_OBJ)
	$(CC) $(LDFLAGS) -o $@ $^

$(BUILD_DIR)/%.o: src/%.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/test_board.o: tests/test_board.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/test_bot.o: tests/test_bot.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/test_net.o: tests/test_net.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

run: $(TARGET)
	./$(TARGET)

test: $(TARGET) $(TEST_BIN) $(BOT_TEST_BIN) $(NET_TEST_BIN)
	./$(TEST_BIN)
	./$(BOT_TEST_BIN)
	./$(NET_TEST_BIN)
	sh tests/run_tests.sh

test-game: $(TARGET)
	$(PYTHON) tests/test_game.py

# Real host/join console processes: complete games and interrupted connections.
test-network: $(TARGET)
	$(PYTHON) tests/test_network.py

test-replay: $(TARGET)
	$(PYTHON) tests/test_replay.py

valgrind: $(TARGET)
	valgrind $(VALGRIND_FLAGS) ./$(TARGET) < tests/inputs/tie_game.txt > /dev/null

# DRD: Valgrind's thread checker (data races, lock misuse) on the network tests.
drd: $(NET_TEST_BIN)
	valgrind --tool=drd --error-exitcode=1 ./$(NET_TEST_BIN) > /dev/null

# Proof that DRD works: this program has a deliberate race, so DRD must
# report errors. The leading '-' lets make continue after the expected failure.
drd-demo: $(RACE_DEMO_BIN)
	-valgrind --tool=drd --error-exitcode=1 ./$(RACE_DEMO_BIN)

$(RACE_DEMO_BIN): tests/race_demo.c
	$(CC) -std=c99 -g -O0 -pthread -o $@ $<

# Helgrind: same purpose as DRD. Works on glibc (Ubuntu, used in CI);
# Valgrind 3.25 Helgrind crashes on Alpine (musl) even for an empty thread.
helgrind: $(NET_TEST_BIN)
	valgrind --tool=helgrind --error-exitcode=1 ./$(NET_TEST_BIN) > /dev/null

install: $(TARGET)
	install -m 755 $(TARGET) $(PREFIX)/bin/$(TARGET)

clean:
	rm -rf $(BUILD_DIR) $(TARGET) $(TEST_BIN) $(BOT_TEST_BIN) $(NET_TEST_BIN) $(RACE_DEMO_BIN)

-include $(DEPS)
