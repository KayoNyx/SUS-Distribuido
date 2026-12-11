# Compilação no Linux (ou no Windows com mingw32-make).
#   make          compila tudo em bin/
#   make testes   roda os testes unitários e a demo como teste de integração
#   make limpar   apaga binários, objetos, dados e logs

CC      ?= gcc
CFLAGS  ?= -std=gnu11 -O2 -Wall -Wextra
CFLAGS  += -Isrc

ifeq ($(OS),Windows_NT)
  EXE    := .exe
  CFLAGS += -D__USE_MINGW_ANSI_STDIO=1
  LIBS   := -static -pthread -lws2_32
else
  EXE    :=
  LIBS   := -pthread
endif

COMUM_SRC := $(wildcard src/comum/*.c)
COMUM_OBJ := $(patsubst src/comum/%.c,obj/%.o,$(COMUM_SRC))
PROGRAMAS := federal estado municipio cidadao painel demo
BINARIOS  := $(addprefix bin/,$(addsuffix $(EXE),$(PROGRAMAS))) bin/testes$(EXE)

all: $(BINARIOS)

obj/%.o: src/comum/%.c src/comum/*.h | obj
	$(CC) $(CFLAGS) -c $< -o $@

bin/testes$(EXE): tests/testes.c $(COMUM_OBJ) | bin
	$(CC) $(CFLAGS) $^ -o $@ $(LIBS)

bin/%$(EXE): src/%.c $(COMUM_OBJ) | bin
	$(CC) $(CFLAGS) $^ -o $@ $(LIBS)

bin obj:
	mkdir -p $@

testes: all
	./bin/testes$(EXE)
	./bin/demo$(EXE) --quieto

limpar:
	rm -rf bin obj dados logs

.PHONY: all testes limpar
