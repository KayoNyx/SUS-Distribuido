/*
 * municipio.c - Processo do nível MUNICIPAL.
 *
 * Responsabilidades:
 *   - atender o cidadão (pedidos chegam por IPC: Named Pipe no Windows);
 *   - controlar o estoque mensal de vacinas e consultas;
 *   - ler o ID de 64 bits para saber se o cidadão é daqui ou de fora;
 *   - avisar o Estado (RPC) quando atende alguém de fora;
 *   - receber do Estado (RPC) a cota do mês e os avisos de histórico.
 *
 * Uso:  municipio <UF> <codigo> [--limpar] [--quieto]
 */
#include "comum/config.h"
#include "comum/ids.h"
#include "comum/ipc.h"
#include "comum/log.h"
#include "comum/protocolo.h"
#include "comum/rpc.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_HIST 60

static struct {
    int                   ie, codigo;
    const estado_info    *est;
    const municipio_info *mun;
    char                  nome[64];
    char                  arquivo[128];
    pthread_mutex_t       mtx;       /* protege os dados abaixo */
    pthread_mutex_t       mtx_envio; /* um envio da fila por vez */
    int                   mes;
    int                   estoque[N_TIPOS];
    int                   atendidos[N_TIPOS];
    int                   seq;
    char                  hist[MAX_HIST][320];
    int                   n_hist;
    evento_t             *fila; /* notificações ainda não entregues ao Estado */
    int                   n_fila, cap_fila;
} M;

/* ------------------------------------------------------------ persistência */

static void hist_add(const char *fmt, ...) /* chamar com M.mtx travado */
{
    if (M.n_hist == MAX_HIST) {
        memmove(M.hist[0], M.hist[1], sizeof M.hist[0] * (MAX_HIST - 1));
        M.n_hist--;
    }
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(M.hist[M.n_hist++], sizeof M.hist[0], fmt, ap);
    va_end(ap);
}

static void salvar(void) /* chamar com M.mtx travado */
{
    msg_t m;
    msg_init(&m);
    msg_set_int(&m, "mes", M.mes);
    msg_set_int(&m, "vacina", M.estoque[TIPO_VACINA]);
    msg_set_int(&m, "consulta", M.estoque[TIPO_CONSULTA]);
    msg_set_int(&m, "atendidos.vacina", M.atendidos[TIPO_VACINA]);
    msg_set_int(&m, "atendidos.consulta", M.atendidos[TIPO_CONSULTA]);
    msg_set_int(&m, "seq", M.seq);
    msg_set_int(&m, "hist.n", M.n_hist);
    for (int i = 0; i < M.n_hist; i++) msg_set_item(&m, "hist", i, "texto", M.hist[i]);
    msg_set_int(&m, "fila.n", M.n_fila);
    for (int i = 0; i < M.n_fila; i++) {
        const evento_t *e = &M.fila[i];
        msg_set_item(&m, "fila", i, "evento", e->evento);
        msg_set_item(&m, "fila", i, "cidadao", e->cidadao);
        msg_setf_item(&m, "fila", i, "tipo", "%d", e->tipo);
        msg_set_item(&m, "fila", i, "servico", e->servico);
        msg_setf_item(&m, "fila", i, "mes", "%d", e->mes);
    }
    if (msg_salvar_arquivo(&m, M.arquivo) != 0) log_msg(L_ERRO, "Não foi possível gravar %s", M.arquivo);
    msg_free(&m);
}

static void carregar(void)
{
    msg_t m;
    msg_init(&m);
    if (msg_carregar_arquivo(&m, M.arquivo) == 0) {
        M.mes                     = (int)msg_get_int(&m, "mes", 0);
        M.estoque[TIPO_VACINA]    = (int)msg_get_int(&m, "vacina", 0);
        M.estoque[TIPO_CONSULTA]  = (int)msg_get_int(&m, "consulta", 0);
        M.atendidos[TIPO_VACINA]  = (int)msg_get_int(&m, "atendidos.vacina", 0);
        M.atendidos[TIPO_CONSULTA]= (int)msg_get_int(&m, "atendidos.consulta", 0);
        M.seq                     = (int)msg_get_int(&m, "seq", 0);
        int nh = (int)msg_get_int(&m, "hist.n", 0);
        for (int i = 0; i < nh && i < MAX_HIST; i++)
            copiar(M.hist[M.n_hist++], sizeof M.hist[0], msg_get_item(&m, "hist", i, "texto", ""));
        int nf = (int)msg_get_int(&m, "fila.n", 0);
        for (int i = 0; i < nf; i++) {
            M.fila = garantir_espaco(M.fila, M.n_fila, &M.cap_fila, sizeof *M.fila);
            evento_t *e = &M.fila[M.n_fila++];
            memset(e, 0, sizeof *e);
            copiar(e->evento, sizeof e->evento, msg_get_item(&m, "fila", i, "evento", ""));
            copiar(e->cidadao, sizeof e->cidadao, msg_get_item(&m, "fila", i, "cidadao", ""));
            e->tipo = (int)msg_get_item_int(&m, "fila", i, "tipo", 0);
            copiar(e->servico, sizeof e->servico, msg_get_item(&m, "fila", i, "servico", ""));
            e->mes         = (int)msg_get_item_int(&m, "fila", i, "mes", 0);
            e->uf_atendeu  = M.est->codigo;
            e->mun_atendeu = M.codigo;
        }
        log_msg(L_OK, "Estado anterior recuperado do disco: mês %d, estoque %d vacinas / %d consultas",
                M.mes, M.estoque[TIPO_VACINA], M.estoque[TIPO_CONSULTA]);
    }
    msg_free(&m);
}

/* ------------------------------------------------- fila de notificações */

/* Entrega ao Estado as notificações de atendimento externo, na ordem.
 * Se o Estado estiver fora do ar, elas ficam guardadas (inclusive em disco)
 * e são reenviadas depois: o "store-and-forward" garante que nenhuma
 * compensação se perca. */
static void enviar_fila(void)
{
    pthread_mutex_lock(&M.mtx_envio);
    for (;;) {
        pthread_mutex_lock(&M.mtx);
        if (M.n_fila == 0) {
            pthread_mutex_unlock(&M.mtx);
            break;
        }
        evento_t ev = M.fila[0];
        pthread_mutex_unlock(&M.mtx);

        int rc = stub_estado_notificar_atendimento(M.ie, &ev);
        if (rc == RPC_FALHA_REDE) {
            log_msg(L_AVISO, "Notificação %s guardada na fila (Estado indisponível); será reenviada", ev.evento);
            break;
        }
        pthread_mutex_lock(&M.mtx);
        if (M.n_fila > 0 && strcmp(M.fila[0].evento, ev.evento) == 0) {
            memmove(&M.fila[0], &M.fila[1], sizeof M.fila[0] * (size_t)(M.n_fila - 1));
            M.n_fila--;
            salvar();
        }
        pthread_mutex_unlock(&M.mtx);
    }
    pthread_mutex_unlock(&M.mtx_envio);
}

static void *thread_reenvio(void *arg)
{
    (void)arg;
    for (;;) {
        plat_dormir_ms(3000);
        pthread_mutex_lock(&M.mtx);
        int pendentes = M.n_fila;
        pthread_mutex_unlock(&M.mtx);
        if (pendentes > 0) enviar_fila();
    }
    return NULL;
}

/* ------------------------------------------------------------ RPC (servidor) */

static int rpc_receber_cota(const msg_t *a, msg_t *r)
{
    (void)r;
    int mes = (int)msg_get_int(a, "mes", 0);
    int v   = (int)msg_get_int(a, "vacina", 0);
    int c   = (int)msg_get_int(a, "consulta", 0);
    int n   = (int)msg_get_int(a, "n", 0);

    pthread_mutex_lock(&M.mtx);
    /* O Estado reenvia a cota se não recebeu a resposta. Se ela já chegou
     * antes, não pode zerar de novo o estoque do mês (perderia os gastos). */
    if (mes <= M.mes) {
        pthread_mutex_unlock(&M.mtx);
        log_msg(L_INFO, "Cota do mês %d já tinha sido recebida (reenvio ignorado)", mes);
        return 0;
    }
    M.mes                    = mes;
    M.estoque[TIPO_VACINA]   = v; /* a cota é mensal: o saldo do mês anterior não acumula */
    M.estoque[TIPO_CONSULTA] = c;
    hist_add("Mês %d: cota recebida - %d vacinas e %d consultas", mes, v, c);
    for (int i = 0; i < n; i++) hist_add("Mês %d: ajuste %s", mes, msg_get_item(a, "aj", i, "motivo", ""));
    salvar();
    pthread_mutex_unlock(&M.mtx);

    log_msg(L_COTA, "Mês %d: cota recebida -> %d vacinas, %d consultas", mes, v, c);
    for (int i = 0; i < n; i++) log_msg(L_COTA, "   ajuste: %s", msg_get_item(a, "aj", i, "motivo", ""));
    return 0;
}

static int rpc_registrar_historico(const msg_t *a, msg_t *r)
{
    (void)r;
    const char *texto = msg_get_str(a, "texto", "");
    pthread_mutex_lock(&M.mtx);
    hist_add("Aviso: %s", texto);
    salvar();
    pthread_mutex_unlock(&M.mtx);
    log_msg(L_INFO, "Aviso recebido sobre cidadão daqui: %s", texto);
    return 0;
}

static int rpc_consultar_estoque(const msg_t *a, msg_t *r)
{
    (void)a;
    pthread_mutex_lock(&M.mtx);
    msg_set_int(r, "mes", M.mes);
    msg_set_int(r, "vacina", M.estoque[TIPO_VACINA]);
    msg_set_int(r, "consulta", M.estoque[TIPO_CONSULTA]);
    msg_set_int(r, "atendidos.vacina", M.atendidos[TIPO_VACINA]);
    msg_set_int(r, "atendidos.consulta", M.atendidos[TIPO_CONSULTA]);
    msg_set_int(r, "fila", M.n_fila);
    pthread_mutex_unlock(&M.mtx);
    msg_set(r, "nome", M.nome);
    return 0;
}

/* Recebe as chamadas RPC do Estado (e do painel) e chama a função certa. */
static int despachar(const char *proc, const msg_t *a, msg_t *r)
{
    if (strcmp(proc, "municipio.receber_cota") == 0) return rpc_receber_cota(a, r);
    if (strcmp(proc, "municipio.registrar_historico") == 0) return rpc_registrar_historico(a, r);
    if (strcmp(proc, "municipio.consultar_estoque") == 0) return rpc_consultar_estoque(a, r);
    msg_setf(r, "rpc.erro", "procedimento desconhecido: %s", proc);
    return -1;
}

/* ------------------------------------------------------------ atendimento */

static void responder(msg_t *r, const char *status, const char *fmt, ...)
{
    char texto[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(texto, sizeof texto, fmt, ap);
    va_end(ap);
    msg_set(r, "status", status);
    msg_set(r, "mensagem", texto);
    pthread_mutex_lock(&M.mtx);
    msg_set_int(r, "vacina", M.estoque[TIPO_VACINA]);
    msg_set_int(r, "consulta", M.estoque[TIPO_CONSULTA]);
    msg_set_int(r, "mes", M.mes);
    pthread_mutex_unlock(&M.mtx);
}

static void atender(const msg_t *q, msg_t *r)
{
    const char *id_txt  = msg_get_str(q, "id", "");
    const char *cpf     = msg_get_str(q, "cpf", "");
    const char *servico = msg_get_str(q, "servico", "");
    int         tipo    = tipo_de_texto(msg_get_str(q, "tipo_atendimento", ""));

    log_msg(L_IPC, "<- pedido de atendimento: %s (%s), cidadão ID %s", tipo_nome(tipo), servico, id_txt);

    uint64_t id;
    if (tipo < 0 || id_de_texto(id_txt, &id) != 0) {
        responder(r, "RECUSADO", "Pedido inválido: informe VACINA ou CONSULTA e um ID numérico");
        log_msg(L_AVISO, "Pedido recusado: dados mal formados");
        return;
    }
    if (!servico_bit(tipo, servico)) {
        responder(r, "RECUSADO", "Serviço '%s' não existe para %s", servico, tipo_nome(tipo));
        log_msg(L_AVISO, "Pedido recusado: serviço desconhecido");
        return;
    }

    /* 1) Leitura do ID de 64 bits (operações de bits) */
    id_partes p = id_decodificar(id);
    char idf[48];
    id_formatar(id, idf, sizeof idf);
    int  ie_origem = estado_indice_por_codigo(p.estado);
    bool local     = p.estado == (unsigned)M.est->codigo && p.municipio == (unsigned)M.codigo;
    char origem_nome[80];
    if (ie_origem >= 0) nome_municipio(ie_origem, (int)p.municipio, origem_nome, sizeof origem_nome);
    else snprintf(origem_nome, sizeof origem_nome, "%s-%02u", uf_sigla(p.estado), p.municipio);
    const char *de_onde = "cidadão de FORA";
    if (local) de_onde = "cidadão LOCAL";
    log_msg(L_INFO, "ID %s decodificado: cidadão=%" PRIu64 " | estado=%u (%s) | município=%u  =>  %s",
            idf, p.cidadao, p.estado, uf_sigla(p.estado), p.municipio, de_onde);

    /* 2) Validação do cidadão no cadastro (fica no Estado de origem) */
    validacao_t val;
    if (stub_estado_validar_cidadao(M.ie, id_txt, cpf, &val) == RPC_OK && val.valido == 0) {
        responder(r, "RECUSADO", "Identificação não confere: %s", val.motivo);
        log_msg(L_AVISO, "Atendimento recusado: %s", val.motivo);
        return;
    }
    if (val.valido == 1)
        log_msg(L_OK, "Cidadão validado: %s (%s)", val.nome, val.municipio);
    else
        log_msg(L_AVISO, "Cadastro indisponível agora: atendimento segue (acesso universal), validação pendente");

    /* 3) Este município não oferece o serviço (ex.: não tem cardiologista):
     *    pede ao Estado o município mais próximo que oferece. */
    if (!municipio_oferece(M.mun, tipo, servico)) {
        log_msg(L_AVISO, "Este município não oferece %s (%s): pedindo ao Estado outro município",
                tipo_nome(tipo), servico);
        indicacao_t ind;
        int rc = stub_estado_indicar_municipio(M.ie, M.codigo, tipo, servico, &ind);
        if (rc == RPC_OK && ind.encontrado) {
            responder(r, "REDIRECIONADO", "Procure %s (%d km). Rota: %s", ind.destino_nome, ind.distancia_km,
                      ind.rota);
            msg_set_int(r, "destino", ind.destino);
            msg_set(r, "destino_nome", ind.destino_nome);
            msg_set_int(r, "distancia_km", ind.distancia_km);
            msg_set(r, "rota", ind.rota);
            log_msg(L_IPC, "-> cidadão encaminhado para %s", ind.destino_nome);
        } else if (rc == RPC_OK) {
            responder(r, "INDISPONIVEL", "Nenhum município do estado oferece %s (%s)", tipo_nome(tipo), servico);
            log_msg(L_AVISO, "Nenhum município do estado oferece o serviço");
        } else {
            responder(r, "INDISPONIVEL", "Este município não oferece %s (%s) e o Estado não respondeu; tente mais tarde",
                      tipo_nome(tipo), servico);
            log_msg(L_AVISO, "Estado fora do ar: não foi possível indicar outro município");
        }
        return;
    }

    /* 4) Atende. Ninguém fica sem atendimento: se a cota do mês acabou, o
     *    estoque fica negativo e o município continua atendendo. */
    pthread_mutex_lock(&M.mtx);
    M.estoque[tipo]--;
    M.atendidos[tipo]++;
    M.seq++;
    evento_t ev;
    memset(&ev, 0, sizeof ev);
    /* o PID entra no nome para o evento continuar único mesmo se o processo
     * for reiniciado com --limpar (o contador seq volta a zero) */
    snprintf(ev.evento, sizeof ev.evento, "%s-%02d-M%d-P%d-%04d", M.est->sigla, M.codigo, M.mes, plat_pid(), M.seq);
    copiar(ev.cidadao, sizeof ev.cidadao, id_txt);
    ev.tipo = tipo;
    copiar(ev.servico, sizeof ev.servico, servico);
    ev.mes         = M.mes;
    ev.uf_atendeu  = M.est->codigo;
    ev.mun_atendeu = M.codigo;
    if (local)
        hist_add("Mês %d: %s (%s) para cidadão %s local", M.mes, tipo_nome(tipo), servico, idf);
    else
        hist_add("Mês %d: %s (%s) para cidadão %s de fora", M.mes, tipo_nome(tipo), servico, idf);
    if (!local) {
        M.fila = garantir_espaco(M.fila, M.n_fila, &M.cap_fila, sizeof *M.fila);
        M.fila[M.n_fila++] = ev;
    }
    salvar();
    int restante = M.estoque[tipo];
    pthread_mutex_unlock(&M.mtx);

    if (restante < 0)
        log_msg(L_AVISO, "%s (%s) realizada ACIMA da cota do mês. Estoque de %s agora: %d", tipo_nome(tipo), servico,
                tipo_nome(tipo), restante);
    else
        log_msg(L_OK, "%s (%s) realizada. Estoque de %s agora: %d", tipo_nome(tipo), servico, tipo_nome(tipo),
                restante);

    /* 5) Cidadão de fora: avisar o Estado para a compensação no próximo mês */
    if (!local) {
        log_msg(L_INFO, "Cidadão é de %s: notificando o Estado (evento %s)", origem_nome, ev.evento);
        enviar_fila();
    }

    /* com o Estado fora do ar não temos o nome do cidadão: mostra o ID */
    const char *nome_cidadao = "";
    const char *para_quem    = idf;
    if (val.valido == 1) {
        nome_cidadao = val.nome;
        para_quem    = val.nome;
    }
    responder(r, "ATENDIDO", "%s (%s) realizada em %s para %s", tipo_nome(tipo), servico, M.nome, para_quem);
    msg_set_int(r, "local", local);
    msg_set(r, "evento", ev.evento);
    msg_set(r, "cidadao_nome", nome_cidadao);
    log_msg(L_IPC, "-> resposta enviada ao cidadão: ATENDIDO");
}

/* ------------------------------------------------------------ IPC (servidor) */

static void *thread_cliente_ipc(void *arg)
{
    ipc_conexao *c = arg;
    msg_t q, r;
    msg_init(&q);
    msg_init(&r);
    while (ipc_receber(c, &q) == 0) {
        msg_limpar(&r);
        const char *tipo = msg_get_str(&q, "tipo", "");
        if (strcmp(tipo, "ATENDER") == 0) {
            atender(&q, &r);
        } else if (strcmp(tipo, "ESTOQUE") == 0) {
            rpc_consultar_estoque(&q, &r);
            msg_set(&r, "status", "OK");
        } else if (strcmp(tipo, "HISTORICO") == 0) {
            pthread_mutex_lock(&M.mtx);
            msg_set_int(&r, "n", M.n_hist);
            for (int i = 0; i < M.n_hist; i++) msg_set_item(&r, "h", i, "texto", M.hist[i]);
            pthread_mutex_unlock(&M.mtx);
            msg_set(&r, "status", "OK");
        } else {
            msg_set(&r, "status", "ERRO");
            msg_setf(&r, "mensagem", "tipo de pedido desconhecido: %s", tipo);
        }
        if (ipc_enviar(c, &r) != 0) break;
    }
    ipc_fechar(c);
    msg_free(&q);
    msg_free(&r);
    return NULL;
}

int main(int argc, char **argv)
{
    plat_preparar_console();
    if (argc < 3) {
        fprintf(stderr, "Uso: municipio <UF> <codigo> [--limpar] [--quieto]\n");
        return 1;
    }
    bool limpar = false, quieto = false;
    for (int i = 3; i < argc; i++) {
        if (strcmp(argv[i], "--limpar") == 0) limpar = true;
        if (strcmp(argv[i], "--quieto") == 0) quieto = true;
    }
    plat_ir_para_raiz_do_projeto();
    config_carregar();
    net_iniciar();

    M.ie     = estado_indice_por_sigla(argv[1]);
    M.codigo = atoi(argv[2]);
    M.mun    = municipio_info_de(M.ie, M.codigo);
    if (!M.mun) {
        fprintf(stderr, "Município inválido: %s %s\n", argv[1], argv[2]);
        return 1;
    }
    M.est = &ESTADOS[M.ie];
    pthread_mutex_init(&M.mtx, NULL);
    pthread_mutex_init(&M.mtx_envio, NULL);
    nome_municipio(M.ie, M.codigo, M.nome, sizeof M.nome);

    plat_criar_pasta("dados");
    plat_criar_pasta("logs");
    char arq_log[128];
    snprintf(arq_log, sizeof arq_log, "logs/%s-%02d.log", M.est->sigla, M.codigo);
    snprintf(M.arquivo, sizeof M.arquivo, "dados/municipio_%s_%02d.txt", M.est->sigla, M.codigo);
    log_iniciar(M.nome, !quieto, arq_log, limpar);
    rpc_definir_identidade(M.nome);

    if (limpar) plat_remover(M.arquivo);
    else carregar();

    endereco_t meu = config_municipio(M.ie, M.codigo);
    if (rpc_servidor_iniciar(CFG.escuta, meu.porta, despachar) != 0) {
        log_msg(L_ERRO, "Não foi possível abrir a porta RPC %d", meu.porta);
        return 1;
    }
    char pipe[64];
    config_nome_pipe(M.ie, M.codigo, pipe, sizeof pipe);
    ipc_servidor *ipc = ipc_servidor_criar(pipe);
    if (!ipc) {
        log_msg(L_ERRO, "Não foi possível criar o canal IPC %s", pipe);
        return 1;
    }
    plat_thread(thread_reenvio, NULL);
    log_msg(L_OK, "Município no ar | RPC porta %d | IPC %s '%s'", meu.porta, ipc_mecanismo(), pipe);
    if (M.n_fila > 0) enviar_fila();

    for (;;) {
        ipc_conexao *c = ipc_servidor_aceitar(ipc);
        if (!c) {
            plat_dormir_ms(50);
            continue;
        }
        if (plat_thread(thread_cliente_ipc, c) != 0) ipc_fechar(c);
    }
    return 0;
}
