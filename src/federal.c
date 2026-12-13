/*
 * federal.c - Processo do nível FEDERAL (Ministério da Saúde, "na nuvem").
 *
 * Responsabilidades:
 *   - ciclo mensal: perguntar pendências a cada Estado, calcular a
 *     compensação INTERESTADUAL e enviar o lote do mês (Socket TCP);
 *   - não se envolve nos acertos internos de cada estado;
 *   - repassar validações de cadastro entre estados (o cadastro de cada
 *     cidadão fica no estado de origem).
 *
 * Garantia contra perda/duplicação: o Federal só confirma o recebimento
 * das pendências depois de gravá-las em disco, e ignora eventos repetidos
 * (cada evento tem um identificador único).
 *
 * Uso:  federal [--limpar] [--quieto]
 */
#include "comum/ids.h"
#include "comum/log.h"
#include "comum/protocolo.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int  ie;        /* estado que recebe o ajuste */
    int  municipio;
    int  tipo;
    int  delta;
    int  lote;      /* mês do primeiro lote em que foi enviado (0 = ainda não enviado) */
    char motivo[200];
} ajuste_federal;

/* Evento interestadual já contabilizado (para não aplicar o ajuste duas vezes). */
typedef struct {
    char evento[48];
    int  mes;
} evento_processado;

static struct {
    pthread_mutex_t mtx;   /* dados */
    pthread_mutex_t ciclo; /* um ciclo mensal por vez */
    int             mes;
    evento_processado *processados; int n_proc, cap_proc;
    ajuste_federal *aj; int n_aj, cap_aj; /* ajustes a aplicar no próximo lote */
    bool            online[MAX_ESTADOS];
    const char     *arquivo;
} F;

static void salvar(void) /* com F.mtx travado */
{
    msg_t m;
    msg_init(&m);
    msg_set_int(&m, "mes", F.mes);
    msg_set_int(&m, "processados.n", F.n_proc);
    for (int i = 0; i < F.n_proc; i++) {
        msg_set_item(&m, "processados", i, "evento", F.processados[i].evento);
        msg_setf_item(&m, "processados", i, "mes", "%d", F.processados[i].mes);
    }
    msg_set_int(&m, "ajustes.n", F.n_aj);
    for (int i = 0; i < F.n_aj; i++) {
        msg_setf_item(&m, "ajustes", i, "ie", "%d", F.aj[i].ie);
        msg_setf_item(&m, "ajustes", i, "municipio", "%d", F.aj[i].municipio);
        msg_setf_item(&m, "ajustes", i, "tipo", "%d", F.aj[i].tipo);
        msg_setf_item(&m, "ajustes", i, "delta", "%d", F.aj[i].delta);
        msg_setf_item(&m, "ajustes", i, "lote", "%d", F.aj[i].lote);
        msg_set_item(&m, "ajustes", i, "motivo", F.aj[i].motivo);
    }
    if (msg_salvar_arquivo(&m, F.arquivo) != 0) log_msg(L_ERRO, "Falha ao gravar %s", F.arquivo);
    msg_free(&m);
}

static void carregar(void)
{
    msg_t m;
    msg_init(&m);
    if (msg_carregar_arquivo(&m, F.arquivo) == 0) {
        F.mes = (int)msg_get_int(&m, "mes", 0);
        int np = (int)msg_get_int(&m, "processados.n", 0);
        for (int i = 0; i < np; i++) {
            F.processados = garantir_espaco(F.processados, F.n_proc, &F.cap_proc, sizeof *F.processados);
            evento_processado *p = &F.processados[F.n_proc++];
            copiar(p->evento, sizeof p->evento, msg_get_item(&m, "processados", i, "evento", ""));
            p->mes = (int)msg_get_item_int(&m, "processados", i, "mes", 0);
        }
        int na = (int)msg_get_int(&m, "ajustes.n", 0);
        for (int i = 0; i < na; i++) {
            ajuste_federal a;
            a.ie        = (int)msg_get_item_int(&m, "ajustes", i, "ie", -1);
            a.municipio = (int)msg_get_item_int(&m, "ajustes", i, "municipio", 0);
            a.tipo      = (int)msg_get_item_int(&m, "ajustes", i, "tipo", -1);
            a.delta     = (int)msg_get_item_int(&m, "ajustes", i, "delta", 0);
            a.lote      = (int)msg_get_item_int(&m, "ajustes", i, "lote", 0);
            copiar(a.motivo, sizeof a.motivo, msg_get_item(&m, "ajustes", i, "motivo", ""));
            /* o arquivo pode ter sido editado ou corrompido: descarta o que não faz sentido */
            if (a.ie < 0 || a.ie >= N_ESTADOS || a.tipo < 0 || a.tipo >= N_TIPOS) {
                log_msg(L_AVISO, "Ajuste %d do arquivo é inválido e foi ignorado", i);
                continue;
            }
            F.aj = garantir_espaco(F.aj, F.n_aj, &F.cap_aj, sizeof *F.aj);
            F.aj[F.n_aj++] = a;
        }
        log_msg(L_OK, "Estado anterior recuperado: mês %d, %d ajustes a aplicar", F.mes, F.n_aj);
    }
    msg_free(&m);
}

static bool ja_processado(const char *ev) /* com F.mtx travado */
{
    for (int i = 0; i < F.n_proc; i++)
        if (strcmp(F.processados[i].evento, ev) == 0) return true;
    return false;
}

/* Um estado só reenvia pendências do ciclo anterior, então eventos de
 * meses antigos podem ser esquecidos (com F.mtx travado). */
static void esquecer_eventos_antigos(int mes_atual)
{
    int j = 0;
    for (int i = 0; i < F.n_proc; i++)
        if (F.processados[i].mes >= mes_atual - 3) F.processados[j++] = F.processados[i];
    F.n_proc = j;
}

static void adicionar_ajuste(int ie, int mun, int tipo, int delta, const char *motivo) /* com F.mtx */
{
    F.aj = garantir_espaco(F.aj, F.n_aj, &F.cap_aj, sizeof *F.aj);
    ajuste_federal *a = &F.aj[F.n_aj++];
    a->ie        = ie;
    a->municipio = mun;
    a->tipo      = tipo;
    a->delta     = delta;
    a->lote      = 0;
    copiar(a->motivo, sizeof a->motivo, motivo);
}

/* ======================================================== ciclo mensal */

/* Pergunta ao estado se ele tem pendências. Devolve o status (texto) e
 * quantas pendências chegaram, ou -1 se o estado não respondeu. */
static int consultar_pendencias(int ie, int mes, char *status, size_t n_status)
{
    char dest[32];
    nome_estado(ie, dest, sizeof dest);
    copiar(status, n_status, "SEM_RESPOSTA");
    sock_t s = net_conectar(CFG.estado_socket[ie].host, CFG.estado_socket[ie].porta, 2000);
    if (s == SOCK_INVALIDO) {
        log_msg(L_ERRO, "%s não respondeu; as pendências dele ficam para o próximo ciclo", dest);
        return -1;
    }
    msg_t m;
    msg_init(&m);
    msg_set(&m, "tipo", "CONSULTAR_PENDENCIAS");
    msg_set_int(&m, "mes", mes);
    log_msg(L_SOCKET, "-> %s  CONSULTAR_PENDENCIAS (mês %d)", dest, mes);
    int recebidas = -1;
    if (msg_enviar(s, &m) == 0 && msg_receber(s, &m) == 0) {
        const char *tipo = msg_get_str(&m, "tipo", "");
        copiar(status, n_status, tipo);
        if (strcmp(tipo, "LIMPO") == 0) {
            log_msg(L_SOCKET, "<- %s  LIMPO", dest);
            recebidas = 0;
        } else if (strcmp(tipo, "COM_PENDENCIAS") == 0) {
            int esperadas = (int)msg_get_int(&m, "quantidade", 0);
            log_msg(L_SOCKET, "<- %s  COM_PENDENCIAS quantidade=%d (buscando itens adicionais...)", dest, esperadas);
            recebidas = 0;
            msg_t item;
            msg_init(&item);
            bool ok = false;
            /* o mutex só é travado na hora de mexer nos dados, nunca
             * enquanto espera a próxima mensagem chegar pela rede */
            while (msg_receber(s, &item) == 0) {
                const char *t = msg_get_str(&item, "tipo", "");
                if (strcmp(t, "FIM_PENDENCIAS") == 0) { ok = true; break; }
                if (strcmp(t, "PENDENCIA") != 0) break;
                recebidas++;

                const char *ev = msg_get_str(&item, "evento", "");
                uint64_t id = msg_get_u64(&item, "cidadao", 0);
                int tipo_at  = tipo_de_texto(msg_get_str(&item, "tipo_atendimento", ""));
                int uf_or    = (int)msg_get_int(&item, "uf_origem", 0);
                int mun_or   = (int)msg_get_int(&item, "mun_origem", 0);
                int mun_at   = (int)msg_get_int(&item, "mun_atendeu", 0);
                int mes_ev   = (int)msg_get_int(&item, "mes", 0);
                int ie_or    = estado_indice_por_codigo((unsigned)uf_or);
                char idf[48], nome_or[80], nome_at[80];
                id_formatar(id, idf, sizeof idf);
                nome_municipio(ie, mun_at, nome_at, sizeof nome_at);
                if (ie_or >= 0) nome_municipio(ie_or, mun_or, nome_or, sizeof nome_or);
                else snprintf(nome_or, sizeof nome_or, "%s-%02d", uf_sigla((unsigned)uf_or), mun_or);

                if (ie_or < 0 || tipo_at < 0) {
                    log_msg(L_AVISO, "   pendência %s com origem desconhecida (ignorada)", ev);
                    continue;
                }
                char motivo_menos[200], motivo_mais[200];
                snprintf(motivo_menos, sizeof motivo_menos, "-1 %s: cidadão %s foi atendido em %s (mês %d)",
                         tipo_nome(tipo_at), idf, nome_at, mes_ev);
                snprintf(motivo_mais, sizeof motivo_mais, "+1 %s: atendeu cidadão %s de %s (mês %d)",
                         tipo_nome(tipo_at), idf, nome_or, mes_ev);

                pthread_mutex_lock(&F.mtx);
                bool repetida = ja_processado(ev);
                if (!repetida) {
                    adicionar_ajuste(ie_or, mun_or, tipo_at, -1, motivo_menos);
                    adicionar_ajuste(ie, mun_at, tipo_at, +1, motivo_mais);
                    F.processados = garantir_espaco(F.processados, F.n_proc, &F.cap_proc, sizeof *F.processados);
                    copiar(F.processados[F.n_proc].evento, sizeof F.processados[0].evento, ev);
                    F.processados[F.n_proc].mes = F.mes; /* mês em que chegou aqui */
                    F.n_proc++;
                }
                pthread_mutex_unlock(&F.mtx);

                if (repetida)
                    log_msg(L_AVISO, "   pendência %s já processada antes (ignorada)", ev);
                else
                    log_msg(L_SOCKET, "<- %s  PENDENCIA %s: %s de %s atendido em %s", dest, ev,
                            tipo_nome(tipo_at), nome_or, nome_at);
            }
            pthread_mutex_lock(&F.mtx);
            salvar(); /* grava ANTES de confirmar */
            pthread_mutex_unlock(&F.mtx);
            msg_free(&item);

            if (ok) {
                msg_limpar(&m);
                msg_set(&m, "tipo", "CONFIRMAR_RECEBIMENTO");
                msg_set_int(&m, "quantidade", recebidas);
                msg_enviar(s, &m);
                log_msg(L_SOCKET, "-> %s  CONFIRMAR_RECEBIMENTO (%d)", dest, recebidas);
                msg_receber(s, &m);
            } else {
                log_msg(L_ERRO, "Lista de pendências de %s veio incompleta; será pedida de novo", dest);
            }
        }
    } else {
        log_msg(L_ERRO, "Falha ao consultar %s", dest);
    }
    msg_free(&m);
    net_fechar(s);
    return recebidas;
}

/* Envia o lote do mês para um estado. */
static bool distribuir(int ie, int mes, int total[N_TIPOS])
{
    char dest[32];
    nome_estado(ie, dest, sizeof dest);
    const estado_info *e = &ESTADOS[ie];

    msg_t q, r;
    msg_init(&q);
    msg_init(&r);
    total[TIPO_VACINA]   = CFG.cota[TIPO_VACINA] * e->n_municipios;
    total[TIPO_CONSULTA] = CFG.cota[TIPO_CONSULTA] * e->n_municipios;

    pthread_mutex_lock(&F.mtx);
    int k = 0;
    for (int i = 0; i < F.n_aj; i++) {
        if (F.aj[i].ie != ie) continue;
        if (F.aj[i].tipo < 0 || F.aj[i].tipo >= N_TIPOS) continue; /* nunca escreve fora de total[] */
        total[F.aj[i].tipo] += F.aj[i].delta;
        if (F.aj[i].lote == 0) F.aj[i].lote = mes; /* se for reenviado, o Estado reconhece pelo lote */
        msg_setf_item(&q, "aj", k, "municipio", "%d", F.aj[i].municipio);
        msg_set_item(&q, "aj", k, "tipo", tipo_nome(F.aj[i].tipo));
        msg_setf_item(&q, "aj", k, "delta", "%+d", F.aj[i].delta);
        msg_setf_item(&q, "aj", k, "lote", "%d", F.aj[i].lote);
        msg_set_item(&q, "aj", k, "motivo", F.aj[i].motivo);
        k++;
    }
    salvar(); /* grava o lote antes de enviar: se o Federal cair, reenvia com o mesmo lote */
    pthread_mutex_unlock(&F.mtx);

    msg_set(&q, "tipo", "DISTRIBUIR_COTAS");
    msg_set_int(&q, "mes", mes);
    msg_set_int(&q, "cota_vacina", CFG.cota[TIPO_VACINA]);     /* cota base de cada município */
    msg_set_int(&q, "cota_consulta", CFG.cota[TIPO_CONSULTA]);
    msg_set_int(&q, "vacina_total", total[TIPO_VACINA]);
    msg_set_int(&q, "consulta_total", total[TIPO_CONSULTA]);
    msg_set_int(&q, "n", k);
    log_msg(L_COTA, "Lote do mês %d para %s: %d vacinas, %d consultas (%d ajustes interestaduais)", mes, e->sigla,
            total[TIPO_VACINA], total[TIPO_CONSULTA], k);

    bool ok = false;
    if (socket_requisicao(dest, CFG.estado_socket[ie].host, CFG.estado_socket[ie].porta, &q, &r, 30000) == 0 &&
        strcmp(msg_get_str(&r, "tipo", ""), "OK") == 0)
        ok = true;
    if (ok) { /* ajustes entregues: saem da lista */
        pthread_mutex_lock(&F.mtx);
        int j = 0;
        for (int i = 0; i < F.n_aj; i++)
            if (F.aj[i].ie != ie) F.aj[j++] = F.aj[i];
        F.n_aj = j;
        salvar();
        pthread_mutex_unlock(&F.mtx);
    } else {
        log_msg(L_ERRO, "%s não recebeu o lote; os ajustes dele ficam guardados", dest);
    }
    msg_free(&q);
    msg_free(&r);
    return ok;
}

static void virar_mes(msg_t *res)
{
    pthread_mutex_lock(&F.ciclo);
    pthread_mutex_lock(&F.mtx);
    int atual = F.mes;
    pthread_mutex_unlock(&F.mtx);
    int novo = atual + 1;

    log_msg(L_INFO, "==================== CICLO MENSAL: mês %d -> mês %d ====================", atual, novo);
    msg_set(res, "tipo", "RESULTADO_CICLO");
    msg_set_int(res, "mes", novo);
    msg_set_int(res, "n", N_ESTADOS);

    for (int ie = 0; ie < N_ESTADOS; ie++) {
        char status[32] = "PRIMEIRO_MES";
        int  n = 0;
        if (atual > 0) {
            n = consultar_pendencias(ie, atual, status, sizeof status);
        } else if (ie == 0) {
            log_msg(L_INFO, "Primeira distribuição: ainda não há pendências a consultar");
        }
        msg_set_item(res, "e", ie, "uf", ESTADOS[ie].sigla);
        msg_set_item(res, "e", ie, "pendencias_status", status);
        msg_setf_item(res, "e", ie, "pendencias_n", "%d", n < 0 ? 0 : n);
    }

    pthread_mutex_lock(&F.mtx);
    F.mes = novo;
    esquecer_eventos_antigos(novo);
    salvar();
    pthread_mutex_unlock(&F.mtx);

    for (int ie = 0; ie < N_ESTADOS; ie++) {
        int  total[N_TIPOS];
        bool ok = distribuir(ie, novo, total);
        msg_setf_item(res, "e", ie, "vacina_total", "%d", total[TIPO_VACINA]);
        msg_setf_item(res, "e", ie, "consulta_total", "%d", total[TIPO_CONSULTA]);
        msg_set_item(res, "e", ie, "distribuido", ok ? "1" : "0");
    }
    log_msg(L_OK, "==================== mês %d iniciado ====================", novo);
    pthread_mutex_unlock(&F.ciclo);
}

/* ======================================================== servidor Socket */

static void repassar(sock_t s, const msg_t *q, int ie_destino, const char *tipo_repassado)
{
    msg_t fw, r;
    msg_init(&fw);
    msg_init(&r);
    msg_copiar(&fw, q);
    msg_set(&fw, "tipo", tipo_repassado);
    char dest[32];
    nome_estado(ie_destino, dest, sizeof dest);
    if (ie_destino < 0 ||
        socket_requisicao(dest, CFG.estado_socket[ie_destino].host, CFG.estado_socket[ie_destino].porta, &fw, &r,
                          TIMEOUT_PADRAO_MS) != 0) {
        msg_limpar(&r);
        msg_set(&r, "tipo", "ERRO");
        msg_set(&r, "valido", "-1");
        msg_set(&r, "motivo", "estado de origem indisponível");
    }
    msg_enviar(s, &r);
    msg_free(&fw);
    msg_free(&r);
}

static void tratar(sock_t s)
{
    msg_t q, r;
    msg_init(&q);
    msg_init(&r);
    if (msg_receber(s, &q) == 0) {
        const char *tipo = msg_get_str(&q, "tipo", "");
        /* quem mandou: REGISTRAR_ESTADO traz "uf"; VALIDAR_CIDADAO traz "uf_solicitante" */
        const char *uf = msg_get_str(&q, "uf", "");
        if (*uf == '\0') uf = msg_get_str(&q, "uf_solicitante", "?");
        if (strncmp(tipo, "ADMIN_", 6) != 0) log_msg(L_SOCKET, "<- ESTADO-%s  %s", uf, tipo);

        if (strcmp(tipo, "REGISTRAR_ESTADO") == 0) {
            int ie = estado_indice_por_sigla(uf);
            pthread_mutex_lock(&F.mtx);
            if (ie >= 0) F.online[ie] = true;
            msg_set_int(&r, "mes", F.mes);
            pthread_mutex_unlock(&F.mtx);
            if (ie >= 0) {
                msg_set(&r, "tipo", "OK");
                log_msg(L_OK, "Estado %s (%s) conectado", ESTADOS[ie].sigla, ESTADOS[ie].nome);
            } else {
                msg_set(&r, "tipo", "ERRO");
            }
            msg_enviar(s, &r);
        } else if (strcmp(tipo, "VALIDAR_CIDADAO") == 0) {
            uint64_t id = 0;
            id_de_texto(msg_get_str(&q, "id", ""), &id);
            int ie_or = estado_indice_por_codigo(id_decodificar(id).estado);
            char nome_or[32];
            nome_estado(ie_or, nome_or, sizeof nome_or);
            log_msg(L_INFO, "Repassando validação de cadastro ao estado de origem (%s)", nome_or);
            repassar(s, &q, ie_or, "VALIDAR_CIDADAO");
        } else if (strcmp(tipo, "ADMIN_VIRAR_MES") == 0) {
            virar_mes(&r);
            msg_enviar(s, &r);
        } else if (strcmp(tipo, "ADMIN_STATUS") == 0) {
            pthread_mutex_lock(&F.mtx);
            msg_set(&r, "tipo", "STATUS");
            msg_set_int(&r, "mes", F.mes);
            msg_set_int(&r, "ajustes_pendentes", F.n_aj);
            msg_set_int(&r, "eventos_processados", F.n_proc);
            for (int i = 0; i < N_ESTADOS; i++) {
                msg_set_item(&r, "e", i, "uf", ESTADOS[i].sigla);
                msg_set_item(&r, "e", i, "online", F.online[i] ? "1" : "0");
            }
            pthread_mutex_unlock(&F.mtx);
            msg_enviar(s, &r);
        } else {
            msg_set(&r, "tipo", "ERRO");
            msg_setf(&r, "mensagem", "tipo desconhecido: %s", tipo);
            msg_enviar(s, &r);
        }
    }
    msg_free(&q);
    msg_free(&r);
}

int main(int argc, char **argv)
{
    plat_preparar_console();
    bool limpar = false, quieto = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--limpar") == 0) limpar = true;
        if (strcmp(argv[i], "--quieto") == 0) quieto = true;
    }
    plat_ir_para_raiz_do_projeto();
    config_carregar();
    net_iniciar();
    pthread_mutex_init(&F.mtx, NULL);
    pthread_mutex_init(&F.ciclo, NULL);

    plat_criar_pasta("dados");
    plat_criar_pasta("logs");
    F.arquivo = "dados/federal.txt";
    log_iniciar("FEDERAL", !quieto, "logs/FEDERAL.log", limpar);
    if (limpar) plat_remover(F.arquivo);
    else carregar();

    if (net_servidor_iniciar(CFG.escuta, CFG.federal.porta, tratar) != 0) {
        log_msg(L_ERRO, "Não foi possível abrir a porta %d", CFG.federal.porta);
        return 1;
    }
    log_msg(L_OK, "Ministério da Saúde (Federal) no ar | Socket TCP porta %d | %d estados | cota %d vacinas + %d consultas por município",
            CFG.federal.porta, N_ESTADOS, CFG.cota[TIPO_VACINA], CFG.cota[TIPO_CONSULTA]);
    for (;;) plat_dormir_ms(60000);
    return 0;
}
