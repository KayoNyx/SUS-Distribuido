#include "protocolo.h"

#include "log.h"
#include "rpc.h"

#include <stdio.h>
#include <string.h>

void nome_estado(int ie, char *buf, size_t n)
{
    snprintf(buf, n, "ESTADO-%s", ie >= 0 && ie < N_ESTADOS ? ESTADOS[ie].sigla : "??");
}

void nome_municipio(int ie, int codigo, char *buf, size_t n)
{
    const municipio_info *m = municipio_info_de(ie, codigo);
    snprintf(buf, n, "%s-%02d %s", ie >= 0 && ie < N_ESTADOS ? ESTADOS[ie].sigla : "??", codigo,
             m ? m->nome : "?");
}

int socket_requisicao(const char *destino, const char *host, int porta,
                      const msg_t *req, msg_t *res, int timeout_ms)
{
    log_msg(L_SOCKET, "-> %s  %s", destino, msg_get_str(req, "tipo", "?"));
    msg_limpar(res);
    sock_t s = net_conectar(host, porta, timeout_ms < 2000 ? timeout_ms : 2000);
    if (s == SOCK_INVALIDO) {
        log_msg(L_ERRO, "Socket: %s indisponível (%s:%d)", destino, host, porta);
        return -1;
    }
    net_timeout(s, timeout_ms);
    int rc = (msg_enviar(s, req) == 0 && msg_receber(s, res) == 0) ? 0 : -1;
    net_fechar(s);
    if (rc == 0)
        log_msg(L_SOCKET, "<- %s  %s", destino, msg_get_str(res, "tipo", "?"));
    else
        log_msg(L_ERRO, "Socket: conexão com %s interrompida", destino);
    return rc;
}

/* ------------------------------------------------------------ evento */

void evento_para_msg(const evento_t *ev, msg_t *m)
{
    msg_set(m, "evento", ev->evento);
    msg_set(m, "cidadao", ev->cidadao);
    msg_set(m, "tipo_atendimento", tipo_nome(ev->tipo));
    msg_set(m, "servico", ev->servico);
    msg_set_int(m, "mes", ev->mes);
    msg_set_int(m, "uf_atendeu", ev->uf_atendeu);
    msg_set_int(m, "mun_atendeu", ev->mun_atendeu);
}

void evento_de_msg(const msg_t *m, evento_t *ev)
{
    copiar(ev->evento, sizeof ev->evento, msg_get_str(m, "evento", ""));
    copiar(ev->cidadao, sizeof ev->cidadao, msg_get_str(m, "cidadao", ""));
    ev->tipo = tipo_de_texto(msg_get_str(m, "tipo_atendimento", ""));
    copiar(ev->servico, sizeof ev->servico, msg_get_str(m, "servico", ""));
    ev->mes         = (int)msg_get_int(m, "mes", 0);
    ev->uf_atendeu  = (int)msg_get_int(m, "uf_atendeu", 0);
    ev->mun_atendeu = (int)msg_get_int(m, "mun_atendeu", 0);
}

/* ------------------------------------------------------------ stubs: Estado */

static int chamar_estado(int ie, const char *proc, const msg_t *args, msg_t *res)
{
    char dest[32];
    nome_estado(ie, dest, sizeof dest);
    return rpc_chamar(dest, CFG.estado_rpc[ie].host, CFG.estado_rpc[ie].porta, proc, args, res,
                      TIMEOUT_PADRAO_MS);
}

int stub_estado_validar_cidadao(int ie, const char *id, const char *cpf, validacao_t *out)
{
    msg_t a, r;
    msg_init(&a);
    msg_init(&r);
    msg_set(&a, "id", id);
    msg_set(&a, "cpf", cpf);
    int rc = chamar_estado(ie, "estado.validar_cidadao", &a, &r);
    memset(out, 0, sizeof *out);
    out->valido = -1;
    if (rc == RPC_OK) {
        out->valido = (int)msg_get_int(&r, "valido", -1);
        copiar(out->nome, sizeof out->nome, msg_get_str(&r, "nome", ""));
        copiar(out->municipio, sizeof out->municipio, msg_get_str(&r, "municipio_nome", ""));
        copiar(out->motivo, sizeof out->motivo, msg_get_str(&r, "motivo", ""));
    }
    msg_free(&a);
    msg_free(&r);
    return rc;
}

int stub_estado_notificar_atendimento(int ie, const evento_t *ev)
{
    msg_t a, r;
    msg_init(&a);
    msg_init(&r);
    evento_para_msg(ev, &a);
    int rc = chamar_estado(ie, "estado.notificar_atendimento", &a, &r);
    msg_free(&a);
    msg_free(&r);
    return rc;
}

int stub_estado_indicar_municipio(int ie, int municipio, int tipo, const char *servico, indicacao_t *out)
{
    msg_t a, r;
    msg_init(&a);
    msg_init(&r);
    msg_set_int(&a, "municipio", municipio);
    msg_set(&a, "tipo_atendimento", tipo_nome(tipo));
    msg_set(&a, "servico", servico);
    int rc = chamar_estado(ie, "estado.indicar_municipio", &a, &r);
    memset(out, 0, sizeof *out);
    if (rc == RPC_OK) {
        out->encontrado   = (int)msg_get_int(&r, "encontrado", 0);
        out->destino      = (int)msg_get_int(&r, "destino", 0);
        out->distancia_km = (int)msg_get_int(&r, "distancia_km", 0);
        copiar(out->destino_nome, sizeof out->destino_nome, msg_get_str(&r, "destino_nome", ""));
        copiar(out->rota, sizeof out->rota, msg_get_str(&r, "rota", ""));
        copiar(out->chave, sizeof out->chave, msg_get_str(&r, "chave", ""));
        copiar(out->motivo, sizeof out->motivo, msg_get_str(&r, "motivo", ""));
    }
    msg_free(&a);
    msg_free(&r);
    return rc;
}

int stub_estado_consumir_chave(int ie, const char *chave, int municipio, int tipo, const char *servico,
                               bool *aceita, char *motivo, size_t n_motivo)
{
    msg_t a, r;
    msg_init(&a);
    msg_init(&r);
    msg_set(&a, "chave", chave);
    msg_set_int(&a, "municipio", municipio);
    msg_set(&a, "tipo_atendimento", tipo_nome(tipo));
    msg_set(&a, "servico", servico);
    int rc = chamar_estado(ie, "estado.consumir_chave", &a, &r);
    *aceita = rc == RPC_OK && msg_get_int(&r, "aceita", 0) == 1;
    copiar(motivo, n_motivo, msg_get_str(&r, "motivo", rc == RPC_OK ? "" : "Estado indisponível"));
    msg_free(&a);
    msg_free(&r);
    return rc;
}

/* ------------------------------------------------------------ stubs: Município */

static int chamar_municipio(int ie, int mun, const char *proc, const msg_t *args, msg_t *res, bool silencioso)
{
    endereco_t e = config_municipio(ie, mun);
    if (silencioso) return rpc_chamar_silencioso(e.host, e.porta, proc, args, res, TIMEOUT_PADRAO_MS);
    char dest[64];
    nome_municipio(ie, mun, dest, sizeof dest);
    return rpc_chamar(dest, e.host, e.porta, proc, args, res, TIMEOUT_PADRAO_MS);
}

int stub_municipio_receber_cota(int ie, int mun, int mes, int vacina, int consulta,
                                int n_ajustes, char motivos[][200])
{
    msg_t a, r;
    msg_init(&a);
    msg_init(&r);
    msg_set_int(&a, "mes", mes);
    msg_set_int(&a, "vacina", vacina);
    msg_set_int(&a, "consulta", consulta);
    msg_set_int(&a, "n", n_ajustes);
    for (int i = 0; i < n_ajustes; i++) msg_set_item(&a, "aj", i, "motivo", motivos[i]);
    int rc = chamar_municipio(ie, mun, "municipio.receber_cota", &a, &r, false);
    msg_free(&a);
    msg_free(&r);
    return rc;
}

int stub_municipio_registrar_historico(int ie, int mun, const char *texto)
{
    msg_t a, r;
    msg_init(&a);
    msg_init(&r);
    msg_set(&a, "texto", texto);
    int rc = chamar_municipio(ie, mun, "municipio.registrar_historico", &a, &r, false);
    msg_free(&a);
    msg_free(&r);
    return rc;
}

int stub_municipio_consultar_estoque(int ie, int mun, bool silencioso, int *mes, int estoque[N_TIPOS])
{
    msg_t a, r;
    msg_init(&a);
    msg_init(&r);
    int rc = chamar_municipio(ie, mun, "municipio.consultar_estoque", &a, &r, silencioso);
    if (rc == RPC_OK) {
        if (mes) *mes = (int)msg_get_int(&r, "mes", 0);
        estoque[TIPO_VACINA]   = (int)msg_get_int(&r, "vacina", 0);
        estoque[TIPO_CONSULTA] = (int)msg_get_int(&r, "consulta", 0);
    }
    msg_free(&a);
    msg_free(&r);
    return rc;
}
