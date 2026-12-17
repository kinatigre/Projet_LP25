CC = gcc
CFLAGS = -Wall -Wextra -g -std=c11 -D_XOPEN_SOURCE=700 -Iinclude
LDFLAGS = -lz

BIN_DIR = bin
OBJ_DIR = objects
SRC_DIR = src

SERVER_BIN = $(BIN_DIR)/ftp_server
SERVER_SRCS = $(SRC_DIR)/main_server.c $(SRC_DIR)/server.c $(SRC_DIR)/network.c \
              $(SRC_DIR)/transfer.c $(SRC_DIR)/compress.c
SERVER_OBJS = $(patsubst $(SRC_DIR)/%.c,$(OBJ_DIR)/%.o,$(SERVER_SRCS))

.PHONY: all clean

all: $(SERVER_BIN)

$(SERVER_BIN): $(SERVER_OBJS) | $(BIN_DIR)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c | $(OBJ_DIR)
	$(CC) $(CFLAGS) -c -o $@ $<

$(BIN_DIR) $(OBJ_DIR):
	mkdir -p $@

clean:
	rm -rf $(OBJ_DIR) $(BIN_DIR)
