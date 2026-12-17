#   make           compile bin/ftp_client et bin/ftp_server
#   make test      lance les tests
#   make valgrind  lance les tests sous valgrind
#   make clean     supprime les fichiers générés

CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -g -Iinclude -D_GNU_SOURCE
LDLIBS = -lz -lncurses
HEADERS = $(wildcard include/*.h)

SHARED = objects/transfer.o objects/compress.o objects/network.o
SERVER = objects/main_server.o objects/server.o
CLIENT = objects/main_client.o objects/direct.o objects/client.o objects/ui.o objects/anim.o

.PHONY: all tests test valgrind clean

all: bin/ftp_client bin/ftp_server

tests: all bin/test_transfer bin/fake_server

test: tests
	bash tests/run_tests.sh

valgrind: tests
	bash tests/run_tests.sh valgrind

bin/ftp_client: $(CLIENT) $(SHARED)
	@mkdir -p bin
	$(CC) -o $@ $^ $(LDLIBS)

bin/ftp_server: $(SERVER) $(SHARED)
	@mkdir -p bin
	$(CC) -o $@ $^ $(LDLIBS)

bin/test_transfer: objects/test_transfer.o objects/client.o $(SHARED)
	@mkdir -p bin
	$(CC) -o $@ $^ $(LDLIBS)

bin/fake_server: objects/fake_server.o $(SHARED)
	@mkdir -p bin
	$(CC) -o $@ $^ $(LDLIBS)

# Tout est recompilé si un .h change : simple, et le projet est petit.
objects/%.o: src/%.c $(HEADERS)
	@mkdir -p objects
	$(CC) $(CFLAGS) -c -o $@ $<

objects/%.o: tests/%.c $(HEADERS)
	@mkdir -p objects
	$(CC) $(CFLAGS) -c -o $@ $<

clean:
	rm -rf bin objects
