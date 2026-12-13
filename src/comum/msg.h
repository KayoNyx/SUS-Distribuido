/*
 * msg.h - Formato das mensagens trocadas entre os processos.
 *
 * Uma mensagem é uma lista de campos "chave=valor", uma por linha:
 *
 *     tipo=COM_PENDENCIAS
 *     uf=MG
 *     quantidade=1
 *
 * Listas usam chaves numeradas: "aj.0.municipio", "aj.0.delta", "aj.1...".
 * Quebras de linha e barras nos valores são escapadas (\n, \r, \\).
 *
 * Na rede cada mensagem vai num "quadro": 4 bytes com o tamanho (big-endian)
 * seguidos do texto. Assim o receptor sabe exatamente onde cada mensagem
 * termina, mesmo que o TCP entregue os bytes em pedaços ou grudados.
 *
 * Os IDs de 64 bits trafegam como texto decimal, o que evita o limite de
 * 32 bits de inteiros que formatos como o XML-RPC impõem.
 *
 * O mesmo formato é usado para gravar o estado de cada processo em disco.
 */
#ifndef SUS_MSG_H
#define SUS_MSG_H

#include "net.h"

#define MSG_TAMANHO_MAXIMO (4u * 1024u * 1024u)

typedef struct {
    char *chave;
    char *valor;
} msg_campo;

typedef struct {
    msg_campo *campos;
    int        n;
    int        cap;
} msg_t;

void        msg_init(msg_t *m);
void        msg_limpar(msg_t *m);
void        msg_free(msg_t *m);
void        msg_copiar(msg_t *destino, const msg_t *origem); /* acrescenta campos */

void        msg_set(msg_t *m, const char *chave, const char *valor);
void        msg_setf(msg_t *m, const char *chave, const char *fmt, ...);
void        msg_set_int(msg_t *m, const char *chave, long long v);
void        msg_set_u64(msg_t *m, const char *chave, uint64_t v);

const char *msg_get(const msg_t *m, const char *chave);                    /* NULL se ausente */
const char *msg_get_str(const msg_t *m, const char *chave, const char *padrao);
long long   msg_get_int(const msg_t *m, const char *chave, long long padrao);
uint64_t    msg_get_u64(const msg_t *m, const char *chave, uint64_t padrao);

/* Campos de listas: prefixo.indice.campo */
void        msg_set_item(msg_t *m, const char *prefixo, int i, const char *campo, const char *valor);
void        msg_setf_item(msg_t *m, const char *prefixo, int i, const char *campo, const char *fmt, ...);
const char *msg_get_item(const msg_t *m, const char *prefixo, int i, const char *campo, const char *padrao);
long long   msg_get_item_int(const msg_t *m, const char *prefixo, int i, const char *campo, long long padrao);

/* Serialização */
char       *msg_serializar(const msg_t *m, size_t *tamanho);
int         msg_desserializar(msg_t *m, const char *buf, size_t tamanho);

/* Quadro = 4 bytes com o tamanho do corpo (big-endian) + o corpo.
 * Usado pelo socket (msg_enviar/msg_receber) e pelo Named Pipe (ipc.c). */
char       *msg_montar_quadro(const msg_t *m, size_t *tamanho); /* NULL se grande demais */
long        msg_tamanho_do_quadro(const unsigned char cab[4]);   /* -1 se grande demais */

/* Atalhos para socket TCP */
int         msg_enviar(sock_t s, const msg_t *m);
int         msg_receber(sock_t s, msg_t *m);

/* Persistência em arquivo (gravação atômica: escreve .tmp e renomeia). */
int         msg_salvar_arquivo(const msg_t *m, const char *caminho);
int         msg_carregar_arquivo(msg_t *m, const char *caminho);

#endif
