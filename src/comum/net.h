/*
 * net.h - Sockets TCP portáveis (Winsock no Windows, BSD sockets no Linux).
 *
 * É a base de duas camadas do sistema:
 *   - o protocolo por SOCKET entre Estado e Federal (protocolo.c / federal.c / estado.c)
 *   - o transporte do nosso RPC entre Estado e Município (rpc.c)
 */
#ifndef SUS_NET_H
#define SUS_NET_H

#include "plataforma.h"

#ifdef _WIN32
typedef SOCKET sock_t;
#  define SOCK_INVALIDO INVALID_SOCKET
#else
typedef int sock_t;
#  define SOCK_INVALIDO (-1)
#endif

int    net_iniciar(void);
sock_t net_escutar(const char *host, int porta);
sock_t net_aceitar(sock_t servidor);
sock_t net_conectar(const char *host, int porta, int timeout_ms);
int    net_enviar_tudo(sock_t s, const void *buf, size_t n);
int    net_receber_tudo(sock_t s, void *buf, size_t n);
void   net_timeout(sock_t s, int ms);
void   net_fechar(sock_t s);
/* Testa se há alguém escutando em host:porta. */
bool   net_porta_ativa(const char *host, int porta);

/* Servidor TCP genérico: uma thread aceita conexões e cada cliente é
 * atendido por uma thread própria, que chama tratador(cliente, ctx).
 * A conexão é fechada automaticamente quando o tratador retorna. */
typedef void (*net_tratador)(sock_t cliente, void *ctx);
int    net_servidor_iniciar(const char *host, int porta, net_tratador tratador, void *ctx);

#endif
