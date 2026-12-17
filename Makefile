# Projet LP25 : transferts et client
#
#   make           compile bin/ftp_client
#   make test      lance les tests (aucun serveur nécessaire)
#   make valgrind  lance les tests sous valgrind
#   make clean     supprime les fichiers générés

CC = gcc
CFLAGS = -std=c11 -Wall -Wextra -g -Iinclude -D_GNU_SOURCE
LDLIBS = -lz -lncurses
HEADERS = $(wildcard include/*.h)

# Fichiers temporaires (dossier stubs/), pour tester le client avant que les
# parties de mes camarades soient finies. Ensuite, les remplacer par :
#   NETWORK = objects/network.o
#   UI = objects/ui.o objects/anim.o      (et LDLIBS = -lz -lncurses)
NETWORK = objects/network_stub.o
UI = objects/ui_stub.o

SHARED = objects/transfer.o objects/compress.o $(NETWORK)
CLIENT = objects/main_client.o objects/direct.o objects/client.o $(UI)

.PHONY: all tests test valgrind clean

all: bin/ftp_client

tests: all bin/test_transfer bin/fake_server

test: tests
	bash tests/run_tests.sh

valgrind: tests
	bash tests/run_tests.sh valgrind

bin/ftp_client: $(CLIENT) $(SHARED)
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

objects/%.o: stubs/%.c $(HEADERS)
	@mkdir -p objects
	$(CC) $(CFLAGS) -c -o $@ $<

objects/%.o: tests/%.c $(HEADERS)
	@mkdir -p objects
	$(CC) $(CFLAGS) -c -o $@ $<

clean:
	rm -rf bin objects
