# NeoShell — full project build.

CC       := gcc
CSTD     := -std=c11
WARN     := -Wall -Wextra -Wpedantic -Werror
INCLUDES := -Iinclude
CFLAGS   := $(CSTD) $(WARN) $(INCLUDES) -g
LDLIBS   := -lreadline

SRC_DIR   := src
BUILD_DIR := build
TEST_DIR  := tests/unit

# Every module's sources except main.c (main.c is only linked into the
# real neoshell binary, not into test binaries, so tests can supply
# their own main()).
CORE_SRCS := \
    $(SRC_DIR)/lexer/lexer.c \
    $(SRC_DIR)/lexer/token.c \
    $(SRC_DIR)/ast/ast.c \
    $(SRC_DIR)/parser/parser.c \
    $(SRC_DIR)/expander/expander.c \
    $(SRC_DIR)/redirection/redirection.c \
    $(SRC_DIR)/process/process.c \
    $(SRC_DIR)/builtins/builtins.c \
    $(SRC_DIR)/environment/environment.c \
    $(SRC_DIR)/signals/signals.c \
    $(SRC_DIR)/terminal/terminal.c \
    $(SRC_DIR)/executor/executor.c

CORE_OBJS := $(patsubst $(SRC_DIR)/%.c,$(BUILD_DIR)/%.o,$(CORE_SRCS))

.PHONY: all test valgrind asan clean run valgrind-shell

all: $(BUILD_DIR)/neoshell

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

# --- The real shell binary ---------------------------------------------
$(BUILD_DIR)/neoshell: $(SRC_DIR)/main.c $(CORE_OBJS)
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) $^ -o $@ $(LDLIBS)

run: $(BUILD_DIR)/neoshell
	./$(BUILD_DIR)/neoshell

# --- Unit tests ----------------------------------------------------------
$(BUILD_DIR)/test_lexer: $(TEST_DIR)/test_lexer.c \
                          $(BUILD_DIR)/lexer/lexer.o $(BUILD_DIR)/lexer/token.o
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) $^ -o $@

$(BUILD_DIR)/test_parser: $(TEST_DIR)/test_parser.c \
                           $(BUILD_DIR)/lexer/lexer.o $(BUILD_DIR)/lexer/token.o \
                           $(BUILD_DIR)/ast/ast.o $(BUILD_DIR)/parser/parser.o
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) $^ -o $@

test: $(BUILD_DIR)/test_lexer $(BUILD_DIR)/test_parser $(BUILD_DIR)/neoshell
	./$(BUILD_DIR)/test_lexer
	./$(BUILD_DIR)/test_parser
	bash tests/integration/run_tests.sh ./$(BUILD_DIR)/neoshell

valgrind: $(BUILD_DIR)/test_lexer $(BUILD_DIR)/test_parser
	valgrind --leak-check=full --show-leak-kinds=all \
	         --track-origins=yes --error-exitcode=1 \
	         ./$(BUILD_DIR)/test_lexer
	valgrind --leak-check=full --show-leak-kinds=all \
	         --track-origins=yes --error-exitcode=1 \
	         ./$(BUILD_DIR)/test_parser

valgrind-shell: $(BUILD_DIR)/neoshell
	@echo "echo hello; ls | wc -l; exit" | \
	valgrind --leak-check=full --show-leak-kinds=all \
	         --track-origins=yes --error-exitcode=1 \
	         ./$(BUILD_DIR)/neoshell

asan: CFLAGS += -fsanitize=address,undefined -fno-omit-frame-pointer
asan: clean $(BUILD_DIR)/test_lexer $(BUILD_DIR)/test_parser
	./$(BUILD_DIR)/test_lexer
	./$(BUILD_DIR)/test_parser

clean:
	rm -rf $(BUILD_DIR)
