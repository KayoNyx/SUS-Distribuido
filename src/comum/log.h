/*
 * log.h - Registro de eventos de cada processo.
 *
 * Cada processo escreve linhas no formato:
 *   HH:MM:SS.mmm  NOME-DO-PROCESSO  CANAL   texto
 * O "canal" mostra por onde a mensagem trafegou (SOCKET, RPC, IPC), o que
 * deixa visível na apresentação a troca de mensagens entre os níveis.
 * Tudo também é gravado em logs/<processo>.log.
 */
#ifndef SUS_LOG_H
#define SUS_LOG_H

#include "plataforma.h"

typedef enum {
    L_INFO,
    L_OK,
    L_AVISO,
    L_ERRO,
    L_SOCKET,
    L_RPC,
    L_IPC,
    L_COTA
} log_tipo;

void log_iniciar(const char *nome, bool console, const char *arquivo, bool truncar);
void log_msg(log_tipo tipo, const char *fmt, ...);

#endif
