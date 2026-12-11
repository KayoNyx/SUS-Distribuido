#include "rpc.h"

#include "log.h"

#include <stdio.h>
#include <string.h>

static char             g_identidade[48] = "?";
static pthread_mutex_t  g_mtx_id = PTHREAD_MUTEX_INITIALIZER;
static long long        g_proximo_id = 1;

void rpc_definir_identidade(const char *nome)
{
    copiar(g_identidade, sizeof g_identidade, nome);
}

/* ------------------------------------------------------------ servidor */

static void tratar_chamada(sock_t cliente, void *ctx)
{
    const rpc_procedimento *tabela = ctx;
    msg_t req, res;
    msg_init(&req);
    msg_init(&res);

    if (msg_receber(cliente, &req) == 0) {
        const char *proc      = msg_get_str(&req, "rpc.proc", "");
        const char *origem    = msg_get_str(&req, "rpc.origem", "?");
        bool        silencioso = msg_get_int(&req, "rpc.silencioso", 0) == 1;

        const rpc_procedimento *p = NULL;
        for (int i = 0; tabela[i].nome; i++)
            if (strcmp(tabela[i].nome, proc) == 0) p = &tabela[i];

        if (!silencioso) log_msg(L_RPC, "<- %s chamou %s()", origem, proc);

        if (!p) {
            msg_set(&res, "rpc.status", "ERRO");
            msg_setf(&res, "rpc.erro", "procedimento desconhecido: %s", proc);
        } else if (p->funcao(&req, &res) == 0) {
            msg_set(&res, "rpc.status", "OK");
        } else {
            msg_set(&res, "rpc.status", "ERRO");
            if (!msg_get(&res, "rpc.erro")) msg_set(&res, "rpc.erro", "falha ao executar o procedimento");
        }
        msg_set(&res, "rpc.id", msg_get_str(&req, "rpc.id", "0"));
        msg_enviar(cliente, &res);
    }
    msg_free(&req);
    msg_free(&res);
}

int rpc_servidor_iniciar(const char *host, int porta, const rpc_procedimento *tabela)
{
    return net_servidor_iniciar(host, porta, tratar_chamada, (void *)tabela);
}

/* ------------------------------------------------------------ cliente */

static int chamar(const char *destino, const char *host, int porta, const char *proc,
                  const msg_t *args, msg_t *res, int timeout_ms, bool silencioso)
{
    msg_t req;
    msg_init(&req);
    if (args) msg_copiar(&req, args);
    pthread_mutex_lock(&g_mtx_id);
    long long id = g_proximo_id++;
    pthread_mutex_unlock(&g_mtx_id);
    msg_set(&req, "rpc.proc", proc);
    msg_set(&req, "rpc.origem", g_identidade);
    msg_set_int(&req, "rpc.id", id);
    if (silencioso) msg_set(&req, "rpc.silencioso", "1");

    if (!silencioso) log_msg(L_RPC, "-> %s.%s()", destino ? destino : host, proc);

    msg_limpar(res);
    int    rc = RPC_FALHA_REDE;
    sock_t s  = net_conectar(host, porta, timeout_ms < 2000 ? timeout_ms : 2000);
    if (s != SOCK_INVALIDO) {
        net_timeout(s, timeout_ms);
        if (msg_enviar(s, &req) == 0 && msg_receber(s, res) == 0) {
            rc = strcmp(msg_get_str(res, "rpc.status", ""), "OK") == 0 ? RPC_OK : RPC_ERRO_REMOTO;
        }
        net_fechar(s);
    }
    if (!silencioso) {
        if (rc == RPC_FALHA_REDE)
            log_msg(L_ERRO, "RPC %s.%s(): sem resposta (%s:%d)", destino ? destino : host, proc, host, porta);
        else if (rc == RPC_ERRO_REMOTO)
            log_msg(L_ERRO, "RPC %s.%s(): %s", destino ? destino : host, proc, msg_get_str(res, "rpc.erro", "erro"));
    }
    msg_free(&req);
    return rc;
}

int rpc_chamar(const char *destino, const char *host, int porta, const char *proc,
               const msg_t *args, msg_t *res, int timeout_ms)
{
    return chamar(destino, host, porta, proc, args, res, timeout_ms, false);
}

int rpc_chamar_silencioso(const char *host, int porta, const char *proc,
                          const msg_t *args, msg_t *res, int timeout_ms)
{
    return chamar(NULL, host, porta, proc, args, res, timeout_ms, true);
}
