/*
 * acesso.h - Funções usadas pelas ferramentas (cidadão, painel, demo)
 * para conversar com o sistema já em execução.
 */
#ifndef SUS_ACESSO_H
#define SUS_ACESSO_H

#include "protocolo.h"

/* IPC (cidadão -> município) */
int  acesso_atender(int ie, int mun, const char *id, const char *cpf, int tipo, const char *servico,
                    const char *chave, msg_t *res);
int  acesso_historico(int ie, int mun, msg_t *res);

/* Socket (administração -> Federal) */
int  acesso_virar_mes(msg_t *res);
int  acesso_status_federal(msg_t *res);

/* RPC (administração -> Estado / Município) */
int  acesso_estoque(int ie, int mun, int *mes, int estoque[N_TIPOS]);
int  acesso_listar_cidadaos(int ie, int mun, msg_t *res);
int  acesso_cadastrar(int ie, int mun, const char *nome, const char *cpf, msg_t *res);

/* Impressão */
void acesso_imprimir_estoques(const int destaque_ie[], const int destaque_mun[], int n_destaques);
void acesso_imprimir_ciclo(const msg_t *res);

#endif
