/*
 * rpc.h - Chamada de Procedimento Remoto (RPC) usada entre Estado e Município.
 *
 * Ideia do RPC: o programa chama uma função como se ela fosse local, mas ela
 * executa em OUTRO processo. Quem esconde a rede são os "stubs":
 *
 *   lado cliente (stub)            rede (TCP)            lado servidor
 *   rpc_chamar("estado.validar_cidadao", args)  ------>  a função despachar()
 *     empacota nome + argumentos                         do processo olha o nome,
 *     (marshalling) e espera                             chama a função certa e
 *   <------------------------------------------------   devolve o resultado
 *     desempacota o resultado                            (rpc.status=OK ou ERRO)
 *
 * Cada processo servidor (estado.c e municipio.c) escreve a sua função
 * despachar(), com um if para cada procedimento que ele oferece.
 * A mensagem de chamada leva os campos:
 *   rpc.proc    nome do procedimento
 *   rpc.origem  quem chamou (aparece no log do servidor)
 *   rpc.id      número sequencial da chamada
 * e a resposta leva rpc.status (OK/ERRO) e rpc.erro (texto do erro).
 */
#ifndef SUS_RPC_H
#define SUS_RPC_H

#include "msg.h"

#define RPC_OK          0
#define RPC_FALHA_REDE (-1) /* não conseguiu falar com o servidor */
#define RPC_ERRO_REMOTO (-2) /* o servidor respondeu com erro */

/* Função despachar() do processo servidor: recebe o nome do procedimento e
 * os argumentos, preenche a resposta. Retorna 0 (ok) ou -1 (erro; nesse caso
 * pode preencher "rpc.erro" na resposta). */
typedef int (*rpc_despachante)(const char *proc, const msg_t *args, msg_t *res);

/* Nome deste processo, enviado em rpc.origem. */
void rpc_definir_identidade(const char *nome);

/* Inicia o servidor RPC (thread própria). Cada chamada recebida é passada
 * para a função despachar do processo. */
int  rpc_servidor_iniciar(const char *host, int porta, rpc_despachante despachar);

/* Stub genérico do cliente. 'destino' é só o nome para o log. */
int  rpc_chamar(const char *destino, const char *host, int porta, const char *proc,
                const msg_t *args, msg_t *res, int timeout_ms);

/* Igual a rpc_chamar, mas sem registrar no log (consultas administrativas). */
int  rpc_chamar_silencioso(const char *host, int porta, const char *proc,
                           const msg_t *args, msg_t *res, int timeout_ms);

#endif
