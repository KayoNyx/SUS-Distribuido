/*
 * ipc.h - Comunicação entre processos da MESMA máquina (IPC).
 *
 * Usada entre o cidadão (programa cidadao.exe ou a demonstração) e o
 * processo do Município, que é o "balcão de atendimento" local.
 *
 *   Windows: Named Pipe  \\.\pipe\<nome>   (recusa clientes remotos)
 *   Linux  : Unix Domain Socket  /tmp/<nome>.sock
 *
 * Por cima do canal vão as mesmas mensagens "chave=valor" com quadro de
 * tamanho (msg.h).
 */
#ifndef SUS_IPC_H
#define SUS_IPC_H

#include "msg.h"

typedef struct ipc_servidor ipc_servidor;
typedef struct ipc_conexao  ipc_conexao;

ipc_servidor *ipc_servidor_criar(const char *nome);
ipc_conexao  *ipc_servidor_aceitar(ipc_servidor *s); /* bloqueia até chegar um cliente */
ipc_conexao  *ipc_conectar(const char *nome, int timeout_ms);
int           ipc_enviar(ipc_conexao *c, const msg_t *m);
int           ipc_receber(ipc_conexao *c, msg_t *m);
void          ipc_fechar(ipc_conexao *c);
const char   *ipc_mecanismo(void);

#endif
