/*
 * estado.c - Processo do nível ESTADUAL.
 *
 * Responsabilidades:
 *   - manter o cadastro (identificação) dos cidadãos do estado;
 *   - receber dos municípios (RPC) os avisos de atendimento externo e
 *     separar o que é interno (mesmo estado) do que é interestadual;
 *   - compensação INTERNA: resolvida aqui mesmo na virada do mês;
 *   - compensação INTERESTADUAL: fica pendente até o Federal perguntar
 *     (Socket: CONSULTAR_PENDENCIAS -> LIMPO / COM_PENDENCIAS);
 *   - repassar a cota mensal recebida do Federal para os municípios (RPC);
 *   - indicar o município mais próximo que oferece um serviço que o
 *     município do cidadão não tem (grafo + Dijkstra).
 *
 * Uso:  estado <UF> [--limpar] [--quieto]
 */
#include "comum/cotas.h"
#include "comum/grafo.h"
#include "comum/ids.h"
#include "comum/log.h"
#include "comum/protocolo.h"
#include "comum/rpc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CIDADAOS_INICIAIS_POR_MUNICIPIO 5

typedef struct {
    uint64_t cid; /* 43 bits */
    int      mun;
    char     nome[64];
    char     cpf[12];
} cidadao_t;

typedef struct {
    char     evento[48];
    uint64_t id;          /* ID de 64 bits do cidadão */
    int      tipo;
    char     servico[24];
    int      mes;
    int      uf_origem;   /* código do estado do cidadão */
    int      mun_origem;
    int      mun_atendeu; /* município DESTE estado que atendeu */
} pendencia_t;

/* Evento já recebido de um município (para não contar duas vezes se ele reenviar). */
typedef struct {
    char evento[48];
    int  mes;
} evento_visto;

/* Ajuste de cota com o texto que vai para o histórico do município. */
typedef struct {
    cota_ajuste a;
    char        motivo[200];
} ajuste_texto;

static struct {
    int                ie;
    const estado_info *e;
    char               nome[32];
    char               arq_estado[128], arq_cadastro[128];
    pthread_mutex_t    mtx;
    int                mes;
    cidadao_t         *cid;   int n_cid, cap_cid;
    uint64_t           prox_cid;
    pendencia_t       *pint;  int n_pint, cap_pint; /* internas */
    pendencia_t       *pext;  int n_pext, cap_pext; /* interestaduais abertas */
    evento_visto      *vistos; int n_vistos, cap_vistos;
    cota_municipio     cotas[MAX_MUNICIPIOS + 1];
    bool               cota_entregue[MAX_MUNICIPIOS + 1]; /* o município já recebeu a cota do mês? */
    ajuste_texto      *aj_mes; int n_aj_mes; /* ajustes do mês atual (para o reenvio levar os motivos) */
    bool               distribuindo; /* virada em andamento: a thread de reenvio espera ela terminar */
} E;

/* ======================================================== persistência */

static void salvar_pendencias(msg_t *m, const char *pref, const pendencia_t *v, int n)
{
    char k[64];
    snprintf(k, sizeof k, "%s.n", pref);
    msg_set_int(m, k, n);
    for (int i = 0; i < n; i++) {
        msg_set_item(m, pref, i, "evento", v[i].evento);
        msg_setf_item(m, pref, i, "id", "%" PRIu64, v[i].id);
        msg_setf_item(m, pref, i, "tipo", "%d", v[i].tipo);
        msg_set_item(m, pref, i, "servico", v[i].servico);
        msg_setf_item(m, pref, i, "mes", "%d", v[i].mes);
        msg_setf_item(m, pref, i, "uf_origem", "%d", v[i].uf_origem);
        msg_setf_item(m, pref, i, "mun_origem", "%d", v[i].mun_origem);
        msg_setf_item(m, pref, i, "mun_atendeu", "%d", v[i].mun_atendeu);
    }
}

static void carregar_pendencias(const msg_t *m, const char *pref, pendencia_t **v, int *n, int *cap)
{
    char k[64];
    snprintf(k, sizeof k, "%s.n", pref);
    int total = (int)msg_get_int(m, k, 0);
    for (int i = 0; i < total; i++) {
        *v = garantir_espaco(*v, *n, cap, sizeof **v);
        pendencia_t *p = &(*v)[(*n)++];
        memset(p, 0, sizeof *p);
        copiar(p->evento, sizeof p->evento, msg_get_item(m, pref, i, "evento", ""));
        id_de_texto(msg_get_item(m, pref, i, "id", "0"), &p->id);
        p->tipo        = (int)msg_get_item_int(m, pref, i, "tipo", 0);
        copiar(p->servico, sizeof p->servico, msg_get_item(m, pref, i, "servico", ""));
        p->mes         = (int)msg_get_item_int(m, pref, i, "mes", 0);
        p->uf_origem   = (int)msg_get_item_int(m, pref, i, "uf_origem", 0);
        p->mun_origem  = (int)msg_get_item_int(m, pref, i, "mun_origem", 0);
        p->mun_atendeu = (int)msg_get_item_int(m, pref, i, "mun_atendeu", 0);
    }
}

static void salvar(void) /* com E.mtx travado */
{
    msg_t m;
    msg_init(&m);
    msg_set_int(&m, "mes", E.mes);
    salvar_pendencias(&m, "interna", E.pint, E.n_pint);
    salvar_pendencias(&m, "interestadual", E.pext, E.n_pext);
    msg_set_int(&m, "vistos.n", E.n_vistos);
    for (int i = 0; i < E.n_vistos; i++) {
        msg_set_item(&m, "vistos", i, "evento", E.vistos[i].evento);
        msg_setf_item(&m, "vistos", i, "mes", "%d", E.vistos[i].mes);
    }
    for (int mu = 1; mu <= E.e->n_municipios; mu++) {
        msg_setf_item(&m, "cota", mu, "vacina", "%d", E.cotas[mu].cota[TIPO_VACINA]);
        msg_setf_item(&m, "cota", mu, "consulta", "%d", E.cotas[mu].cota[TIPO_CONSULTA]);
        msg_setf_item(&m, "cota", mu, "entregue", "%d", E.cota_entregue[mu]);
        msg_setf_item(&m, "divida", mu, "vacina", "%d", E.cotas[mu].divida[TIPO_VACINA]);
        msg_setf_item(&m, "divida", mu, "consulta", "%d", E.cotas[mu].divida[TIPO_CONSULTA]);
    }
    if (msg_salvar_arquivo(&m, E.arq_estado) != 0) log_msg(L_ERRO, "Falha ao gravar %s", E.arq_estado);
    msg_free(&m);
}

static void salvar_cadastro(void) /* com E.mtx travado */
{
    msg_t m;
    msg_init(&m);
    msg_set_u64(&m, "proximo", E.prox_cid);
    msg_set_int(&m, "n", E.n_cid);
    for (int i = 0; i < E.n_cid; i++) {
        msg_setf_item(&m, "c", i, "cid", "%" PRIu64, E.cid[i].cid);
        msg_setf_item(&m, "c", i, "mun", "%d", E.cid[i].mun);
        msg_set_item(&m, "c", i, "nome", E.cid[i].nome);
        msg_set_item(&m, "c", i, "cpf", E.cid[i].cpf);
    }
    if (msg_salvar_arquivo(&m, E.arq_cadastro) != 0) log_msg(L_ERRO, "Falha ao gravar %s", E.arq_cadastro);
    msg_free(&m);
}

static const char *NOMES[] = { "Ana", "Bruno", "Carla", "Diego", "Elisa", "Fábio", "Gabriela", "Heitor",
                               "Isabela", "João", "Larissa", "Marcos", "Natália", "Otávio", "Paula",
                               "Rafael", "Sofia", "Tiago", "Vitória", "Wesley" };
static const char *SOBRENOMES[] = { "Silva", "Souza", "Oliveira", "Santos", "Pereira", "Lima", "Costa",
                                    "Ferreira", "Rodrigues", "Almeida", "Gomes", "Ribeiro", "Martins",
                                    "Carvalho", "Rocha", "Araújo", "Barbosa", "Cardoso", "Teixeira", "Melo" };

static void adicionar_cidadao(uint64_t cid, int mun, const char *nome, const char *cpf)
{
    E.cid = garantir_espaco(E.cid, E.n_cid, &E.cap_cid, sizeof *E.cid);
    cidadao_t *c = &E.cid[E.n_cid++];
    c->cid = cid;
    c->mun = mun;
    copiar(c->nome, sizeof c->nome, nome);
    copiar(c->cpf, sizeof c->cpf, cpf);
}

static void carregar_ou_gerar_cadastro(void)
{
    msg_t m;
    msg_init(&m);
    if (msg_carregar_arquivo(&m, E.arq_cadastro) == 0) {
        E.prox_cid = msg_get_u64(&m, "proximo", 1);
        int n = (int)msg_get_int(&m, "n", 0);
        for (int i = 0; i < n; i++) {
            uint64_t cid = 0;
            id_de_texto(msg_get_item(&m, "c", i, "cid", "0"), &cid);
            adicionar_cidadao(cid, (int)msg_get_item_int(&m, "c", i, "mun", 0),
                              msg_get_item(&m, "c", i, "nome", ""), msg_get_item(&m, "c", i, "cpf", ""));
        }
        log_msg(L_OK, "Cadastro carregado: %d cidadãos", E.n_cid);
    } else {
        /* Cadastro inicial fictício e reproduzível (mesmos dados a cada execução). */
        E.prox_cid = 1;
        for (int mu = 1; mu <= E.e->n_municipios; mu++)
            for (int k = 0; k < CIDADAOS_INICIAIS_POR_MUNICIPIO; k++) {
                uint64_t cid = E.prox_cid++;
                /* semente diferente para cada estado, para não repetir CPFs entre GO e MG */
                unsigned semente = (unsigned)(E.e->codigo * 100000 + (int)cid);
                char nome[64], cpf[12];
                snprintf(nome, sizeof nome, "%s %s", NOMES[(semente * 7 + mu) % 20],
                         SOBRENOMES[(semente * 13 + k * 3) % 20]);
                cpf_gerar(semente, cpf);
                adicionar_cidadao(cid, mu, nome, cpf);
            }
        salvar_cadastro();
        log_msg(L_OK, "Cadastro inicial criado: %d cidadãos (%d por município)", E.n_cid,
                CIDADAOS_INICIAIS_POR_MUNICIPIO);
    }
    msg_free(&m);
}

static void carregar_estado(void)
{
    msg_t m;
    msg_init(&m);
    if (msg_carregar_arquivo(&m, E.arq_estado) == 0) {
        E.mes = (int)msg_get_int(&m, "mes", 0);
        carregar_pendencias(&m, "interna", &E.pint, &E.n_pint, &E.cap_pint);
        carregar_pendencias(&m, "interestadual", &E.pext, &E.n_pext, &E.cap_pext);
        int nv = (int)msg_get_int(&m, "vistos.n", 0);
        for (int i = 0; i < nv; i++) {
            E.vistos = garantir_espaco(E.vistos, E.n_vistos, &E.cap_vistos, sizeof *E.vistos);
            evento_visto *v = &E.vistos[E.n_vistos++];
            copiar(v->evento, sizeof v->evento, msg_get_item(&m, "vistos", i, "evento", ""));
            v->mes = (int)msg_get_item_int(&m, "vistos", i, "mes", 0);
        }
        for (int mu = 1; mu <= E.e->n_municipios; mu++) {
            E.cotas[mu].cota[TIPO_VACINA]     = (int)msg_get_item_int(&m, "cota", mu, "vacina", 0);
            E.cotas[mu].cota[TIPO_CONSULTA]   = (int)msg_get_item_int(&m, "cota", mu, "consulta", 0);
            E.cota_entregue[mu]               = msg_get_item_int(&m, "cota", mu, "entregue", 1) == 1;
            E.cotas[mu].divida[TIPO_VACINA]   = (int)msg_get_item_int(&m, "divida", mu, "vacina", 0);
            E.cotas[mu].divida[TIPO_CONSULTA] = (int)msg_get_item_int(&m, "divida", mu, "consulta", 0);
        }
        log_msg(L_OK, "Estado anterior recuperado: mês %d, %d pendências internas, %d interestaduais",
                E.mes, E.n_pint, E.n_pext);
    }
    msg_free(&m);
}

/* ======================================================== cadastro */

/* Procura no cadastro (com E.mtx travado). */
static cidadao_t *achar_cidadao(uint64_t id)
{
    id_partes p = id_decodificar(id);
    if (p.estado != (unsigned)E.e->codigo) return NULL;
    for (int i = 0; i < E.n_cid; i++)
        if (E.cid[i].cid == p.cidadao && E.cid[i].mun == (int)p.municipio) return &E.cid[i];
    return NULL;
}

/* Valida um cidadão DESTE estado e preenche a resposta. */
static void validar_local(const char *id_txt, const char *cpf_txt, msg_t *r)
{
    uint64_t id;
    char     cpf[12];
    if (id_de_texto(id_txt, &id) != 0) {
        msg_set(r, "valido", "0");
        msg_set(r, "motivo", "ID inválido");
        return;
    }
    pthread_mutex_lock(&E.mtx);
    cidadao_t *c = achar_cidadao(id);
    if (!c) {
        msg_set(r, "valido", "0");
        msg_setf(r, "motivo", "ID não encontrado no cadastro de %s", E.e->sigla);
    } else if (cpf_normalizar(cpf_txt, cpf) != 0 || strcmp(cpf, c->cpf) != 0) {
        msg_set(r, "valido", "0");
        msg_set(r, "motivo", "CPF não corresponde ao ID informado");
    } else {
        const municipio_info *mi = municipio_info_de(E.ie, c->mun);
        msg_set(r, "valido", "1");
        msg_set(r, "nome", c->nome);
        msg_setf(r, "municipio_nome", "%s/%s", mi ? mi->nome : "?", E.e->sigla);
    }
    pthread_mutex_unlock(&E.mtx);
}

/* ======================================================== RPC (servidor) */

static int rpc_validar_cidadao(const msg_t *a, msg_t *r)
{
    const char *id_txt = msg_get_str(a, "id", "");
    const char *cpf    = msg_get_str(a, "cpf", "");
    uint64_t    id;
    if (id_de_texto(id_txt, &id) != 0) {
        msg_set(r, "valido", "0");
        msg_set(r, "motivo", "ID inválido");
        return 0;
    }
    id_partes p = id_decodificar(id);
    if (p.estado == (unsigned)E.e->codigo) {
        validar_local(id_txt, cpf, r);
    } else if (estado_indice_por_codigo(p.estado) < 0) {
        msg_set(r, "valido", "0");
        msg_setf(r, "motivo", "estado %s (código %u) não participa da federação simulada", uf_sigla(p.estado), p.estado);
    } else {
        /* O cadastro está em outro estado: pergunta via Federal (Socket). */
        log_msg(L_INFO, "Cidadão de %s: cadastro fica lá, pedindo validação ao Federal", uf_sigla(p.estado));
        msg_t q, resp;
        msg_init(&q);
        msg_init(&resp);
        msg_set(&q, "tipo", "VALIDAR_CIDADAO");
        msg_set(&q, "id", id_txt);
        msg_set(&q, "cpf", cpf);
        msg_set(&q, "uf_solicitante", E.e->sigla);
        if (socket_requisicao("FEDERAL", CFG.federal.host, CFG.federal.porta, &q, &resp, TIMEOUT_PADRAO_MS) == 0) {
            msg_set(r, "valido", msg_get_str(&resp, "valido", "-1"));
            msg_set(r, "nome", msg_get_str(&resp, "nome", ""));
            msg_set(r, "municipio_nome", msg_get_str(&resp, "municipio_nome", ""));
            msg_set(r, "motivo", msg_get_str(&resp, "motivo", ""));
        } else {
            msg_set(r, "valido", "-1");
            msg_set(r, "motivo", "Federal indisponível");
        }
        msg_free(&q);
        msg_free(&resp);
    }
    return 0;
}

static bool evento_ja_visto(const char *ev) /* com E.mtx travado */
{
    for (int i = 0; i < E.n_vistos; i++)
        if (strcmp(E.vistos[i].evento, ev) == 0) return true;
    return false;
}

/* Um reenvio só acontece logo depois do envio original, então eventos de
 * meses antigos não precisam mais ser lembrados (com E.mtx travado). */
static void esquecer_eventos_antigos(int mes_atual)
{
    int j = 0;
    for (int i = 0; i < E.n_vistos; i++)
        if (E.vistos[i].mes >= mes_atual - 3) E.vistos[j++] = E.vistos[i];
    E.n_vistos = j;
}

static int rpc_notificar_atendimento(const msg_t *a, msg_t *r)
{
    (void)r;
    evento_t ev;
    evento_de_msg(a, &ev);
    uint64_t id;
    if (id_de_texto(ev.cidadao, &id) != 0 || ev.tipo < 0) {
        msg_set(r, "rpc.erro", "evento com ID ou tipo inválido");
        return -1;
    }
    id_partes p = id_decodificar(id);
    /* Com o Estado fora do ar o município atende sem validar o ID. Se o ID
     * aponta para um município que não existe, o -1 não teria onde ser
     * aplicado e o +1 criaria vacina do nada: então o evento é recusado. */
    int ie_do_id = estado_indice_por_codigo(p.estado);
    if (ie_do_id < 0 || !municipio_info_de(ie_do_id, (int)p.municipio) || !municipio_info_de(E.ie, ev.mun_atendeu)) {
        msg_set(r, "rpc.erro", "evento com município inexistente");
        return -1;
    }
    char idf[48], atendeu[80], origem[80];
    id_formatar(id, idf, sizeof idf);
    nome_municipio(E.ie, ev.mun_atendeu, atendeu, sizeof atendeu);

    pendencia_t pd;
    memset(&pd, 0, sizeof pd);
    copiar(pd.evento, sizeof pd.evento, ev.evento);
    pd.id          = id;
    pd.tipo        = ev.tipo;
    copiar(pd.servico, sizeof pd.servico, ev.servico);
    pd.mes         = ev.mes;
    pd.uf_origem   = (int)p.estado;
    pd.mun_origem  = (int)p.municipio;
    pd.mun_atendeu = ev.mun_atendeu;

    bool interna = p.estado == (unsigned)E.e->codigo;
    pthread_mutex_lock(&E.mtx);
    if (evento_ja_visto(ev.evento)) {
        pthread_mutex_unlock(&E.mtx);
        log_msg(L_AVISO, "Evento %s já registrado antes (reenvio ignorado)", ev.evento);
        return 0;
    }
    E.vistos = garantir_espaco(E.vistos, E.n_vistos, &E.cap_vistos, sizeof *E.vistos);
    copiar(E.vistos[E.n_vistos].evento, sizeof E.vistos[0].evento, ev.evento);
    E.vistos[E.n_vistos].mes = E.mes; /* mês em que chegou aqui */
    E.n_vistos++;
    if (interna) {
        E.pint = garantir_espaco(E.pint, E.n_pint, &E.cap_pint, sizeof *E.pint);
        E.pint[E.n_pint++] = pd;
    } else {
        E.pext = garantir_espaco(E.pext, E.n_pext, &E.cap_pext, sizeof *E.pext);
        E.pext[E.n_pext++] = pd;
    }
    salvar();
    pthread_mutex_unlock(&E.mtx);

    int ie_origem = estado_indice_por_codigo(p.estado);
    if (ie_origem >= 0) nome_municipio(ie_origem, (int)p.municipio, origem, sizeof origem);
    else snprintf(origem, sizeof origem, "%s-%02u", uf_sigla(p.estado), p.municipio);

    if (interna) {
        log_msg(L_INFO, "Pendência INTERNA registrada: %s atendeu cidadão de %s (%s). Compensação na virada do mês, sem o Federal.",
                atendeu, origem, tipo_nome(ev.tipo));
        /* avisa o município do cidadão (fica no histórico dele) */
        char aviso[400];
        snprintf(aviso, sizeof aviso,
                 "cidadão %s recebeu %s (%s) em %s no mês %d; a cota do município de origem terá -1 no próximo mês",
                 idf, tipo_nome(ev.tipo), ev.servico, atendeu, ev.mes);
        stub_municipio_registrar_historico(E.ie, (int)p.municipio, aviso);
    } else {
        /* O estado de origem fica sabendo na virada do mês, quando o Federal
         * consulta as pendências e manda o ajuste para ele. */
        log_msg(L_INFO, "Pendência INTERESTADUAL registrada: %s atendeu cidadão de %s. Fica aguardando o Federal.",
                atendeu, origem);
    }
    return 0;
}

static int rpc_indicar_municipio(const msg_t *a, msg_t *r)
{
    int         origem  = (int)msg_get_int(a, "municipio", 0);
    int         tipo    = tipo_de_texto(msg_get_str(a, "tipo_atendimento", ""));
    const char *servico = msg_get_str(a, "servico", "");
    if (tipo < 0 || !servico_bit(tipo, servico) || !municipio_info_de(E.ie, origem)) {
        msg_set(r, "rpc.erro", "parâmetros inválidos");
        return -1;
    }

    int dist[MAX_MUNICIPIOS + 1], ant[MAX_MUNICIPIOS + 1];
    grafo_dijkstra(E.e, origem, dist, ant);

    /* Escolhe o município mais perto que oferece o serviço. Não precisa
     * olhar o estoque: todo município atende, mesmo acima da cota. */
    int destino = 0;
    for (int v = 1; v <= E.e->n_municipios; v++) {
        if (v == origem || dist[v] == GRAFO_INFINITO) continue;
        if (!municipio_oferece(municipio_info_de(E.ie, v), tipo, servico)) continue;
        if (destino == 0 || dist[v] < dist[destino]) destino = v;
    }
    if (destino == 0) {
        log_msg(L_AVISO, "Nenhum município de %s oferece %s (%s)", E.e->sigla, tipo_nome(tipo), servico);
        msg_set(r, "encontrado", "0");
        msg_set(r, "motivo", "nenhum município do estado oferece esse serviço");
        return 0;
    }

    /* monta o texto da rota, ex.: "Araguari -> Uberlândia" */
    int  rota[MAX_MUNICIPIOS + 1];
    int  nr = grafo_rota(ant, origem, destino, rota, MAX_MUNICIPIOS + 1);
    char texto_rota[256] = "";
    for (int j = 0; j < nr; j++) {
        const municipio_info *mi = municipio_info_de(E.ie, rota[j]);
        if (j > 0) strncat(texto_rota, " -> ", sizeof texto_rota - strlen(texto_rota) - 1);
        strncat(texto_rota, mi->nome, sizeof texto_rota - strlen(texto_rota) - 1);
    }

    const municipio_info *dest = municipio_info_de(E.ie, destino);
    log_msg(L_INFO, "Rota (Dijkstra): %s = %d km", texto_rota, dist[destino]);
    msg_set(r, "encontrado", "1");
    msg_set_int(r, "destino", destino);
    msg_set(r, "destino_nome", dest->nome);
    msg_set_int(r, "distancia_km", dist[destino]);
    msg_set(r, "rota", texto_rota);
    return 0;
}

static int rpc_listar_cidadaos(const msg_t *a, msg_t *r)
{
    int mun = (int)msg_get_int(a, "municipio", 0);
    int k   = 0;
    pthread_mutex_lock(&E.mtx);
    for (int i = 0; i < E.n_cid; i++) {
        if (mun && E.cid[i].mun != mun) continue;
        uint64_t id;
        id_codificar(E.cid[i].cid, (unsigned)E.e->codigo, (unsigned)E.cid[i].mun, &id);
        msg_setf_item(r, "c", k, "id", "%" PRIu64, id);
        msg_set_item(r, "c", k, "nome", E.cid[i].nome);
        msg_set_item(r, "c", k, "cpf", E.cid[i].cpf);
        msg_setf_item(r, "c", k, "municipio", "%d", E.cid[i].mun);
        k++;
    }
    pthread_mutex_unlock(&E.mtx);
    msg_set_int(r, "n", k);
    return 0;
}

static int rpc_cadastrar_cidadao(const msg_t *a, msg_t *r)
{
    int         mun  = (int)msg_get_int(a, "municipio", 0);
    const char *nome = msg_get_str(a, "nome", "");
    char        cpf[12];
    if (!municipio_info_de(E.ie, mun)) { msg_set(r, "rpc.erro", "município inválido"); return -1; }
    if (!*nome)                         { msg_set(r, "rpc.erro", "nome vazio"); return -1; }
    if (!cpf_valido(msg_get_str(a, "cpf", "")) || cpf_normalizar(msg_get_str(a, "cpf", ""), cpf) != 0) {
        msg_set(r, "rpc.erro", "CPF inválido (dígitos verificadores não conferem)");
        return -1;
    }
    pthread_mutex_lock(&E.mtx);
    for (int i = 0; i < E.n_cid; i++)
        if (strcmp(E.cid[i].cpf, cpf) == 0) {
            pthread_mutex_unlock(&E.mtx);
            msg_set(r, "rpc.erro", "CPF já cadastrado neste estado");
            return -1;
        }
    uint64_t cid = E.prox_cid++, id;
    if (id_codificar(cid, (unsigned)E.e->codigo, (unsigned)mun, &id) != 0) {
        pthread_mutex_unlock(&E.mtx);
        msg_set(r, "rpc.erro", "limite de IDs atingido");
        return -1;
    }
    adicionar_cidadao(cid, mun, nome, cpf);
    salvar_cadastro();
    pthread_mutex_unlock(&E.mtx);

    char idf[48];
    id_formatar(id, idf, sizeof idf);
    log_msg(L_OK, "Novo cidadão cadastrado: %s, ID %" PRIu64 " (%s)", nome, id, idf);
    msg_set_u64(r, "id", id);
    msg_set(r, "id_formatado", idf);
    return 0;
}

static int rpc_status(const msg_t *a, msg_t *r)
{
    (void)a;
    pthread_mutex_lock(&E.mtx);
    msg_set_int(r, "mes", E.mes);
    msg_set_int(r, "pendencias_internas", E.n_pint);
    msg_set_int(r, "pendencias_interestaduais", E.n_pext);
    msg_set_int(r, "cidadaos", E.n_cid);
    pthread_mutex_unlock(&E.mtx);
    return 0;
}

/* Recebe as chamadas RPC dos municípios (e do painel) e chama a função certa. */
static int despachar(const char *proc, const msg_t *a, msg_t *r)
{
    if (strcmp(proc, "estado.validar_cidadao") == 0) return rpc_validar_cidadao(a, r);
    if (strcmp(proc, "estado.notificar_atendimento") == 0) return rpc_notificar_atendimento(a, r);
    if (strcmp(proc, "estado.indicar_municipio") == 0) return rpc_indicar_municipio(a, r);
    if (strcmp(proc, "estado.listar_cidadaos") == 0) return rpc_listar_cidadaos(a, r);
    if (strcmp(proc, "estado.cadastrar_cidadao") == 0) return rpc_cadastrar_cidadao(a, r);
    if (strcmp(proc, "estado.status") == 0) return rpc_status(a, r);
    msg_setf(r, "rpc.erro", "procedimento desconhecido: %s", proc);
    return -1;
}

/* ======================================================== Socket (com o Federal) */

static void sock_consultar_pendencias(sock_t s, const msg_t *q)
{
    pthread_mutex_lock(&E.mtx);
    int          n = E.n_pext;
    pendencia_t *copia = xmalloc(sizeof *copia * (size_t)(n ? n : 1));
    memcpy(copia, E.pext, sizeof *copia * (size_t)n);
    pthread_mutex_unlock(&E.mtx);

    msg_t m;
    msg_init(&m);
    msg_set(&m, "uf", E.e->sigla);
    msg_set(&m, "mes", msg_get_str(q, "mes", "0"));
    if (n == 0) {
        msg_set(&m, "tipo", "LIMPO");
        msg_enviar(s, &m);
        log_msg(L_SOCKET, "-> FEDERAL  LIMPO (nenhuma pendência interestadual)");
        msg_free(&m);
        free(copia);
        return;
    }

    /* cabeçalho (token inicial) avisando que há itens adicionais */
    msg_set(&m, "tipo", "COM_PENDENCIAS");
    msg_set_int(&m, "quantidade", n);
    msg_enviar(s, &m);
    log_msg(L_SOCKET, "-> FEDERAL  COM_PENDENCIAS quantidade=%d", n);

    for (int i = 0; i < n; i++) {
        msg_limpar(&m);
        msg_set(&m, "tipo", "PENDENCIA");
        msg_set_int(&m, "seq", i + 1);
        msg_set(&m, "evento", copia[i].evento);
        msg_set_u64(&m, "cidadao", copia[i].id);
        msg_set(&m, "tipo_atendimento", tipo_nome(copia[i].tipo));
        msg_set(&m, "servico", copia[i].servico);
        msg_set_int(&m, "mes", copia[i].mes);
        msg_set_int(&m, "uf_origem", copia[i].uf_origem);
        msg_set_int(&m, "mun_origem", copia[i].mun_origem);
        msg_set_int(&m, "uf_atendeu", E.e->codigo);
        msg_set_int(&m, "mun_atendeu", copia[i].mun_atendeu);
        msg_enviar(s, &m);
        log_msg(L_SOCKET, "-> FEDERAL  PENDENCIA %d/%d: evento %s, origem %s-%02d", i + 1, n, copia[i].evento,
                uf_sigla((unsigned)copia[i].uf_origem), copia[i].mun_origem);
    }
    msg_limpar(&m);
    msg_set(&m, "tipo", "FIM_PENDENCIAS");
    msg_set_int(&m, "quantidade", n);
    msg_enviar(s, &m);

    /* só apaga depois que o Federal confirmar o recebimento */
    msg_t conf;
    msg_init(&conf);
    if (msg_receber(s, &conf) == 0 && strcmp(msg_get_str(&conf, "tipo", ""), "CONFIRMAR_RECEBIMENTO") == 0) {
        int recebidas = (int)msg_get_int(&conf, "quantidade", 0);
        pthread_mutex_lock(&E.mtx);
        for (int i = 0; i < n; i++) /* remove as que foram enviadas (podem ter chegado novas) */
            for (int j = 0; j < E.n_pext; j++)
                if (strcmp(E.pext[j].evento, copia[i].evento) == 0) {
                    memmove(&E.pext[j], &E.pext[j + 1], sizeof E.pext[0] * (size_t)(E.n_pext - j - 1));
                    E.n_pext--;
                    break;
                }
        salvar();
        pthread_mutex_unlock(&E.mtx);
        log_msg(L_SOCKET, "<- FEDERAL  CONFIRMAR_RECEBIMENTO (%d). Pendências entregues e removidas.", recebidas);
        msg_limpar(&m);
        msg_set(&m, "tipo", "OK");
        msg_enviar(s, &m);
    } else {
        log_msg(L_AVISO, "Federal não confirmou o recebimento: pendências mantidas para a próxima consulta");
    }
    msg_free(&conf);
    msg_free(&m);
    free(copia);
}

/* Manda por RPC a cota do mês para os municípios que ainda não receberam.
 * Quem estiver fora do ar fica marcado e recebe depois (thread_entregar_cotas).
 * Se as duas chamarem ao mesmo tempo, o município ignora a cota repetida. */
static int entregar_cotas(void)
{
    /* copia tudo com o mutex travado e solta antes dos RPCs */
    pthread_mutex_lock(&E.mtx);
    int            mes = E.mes;
    cota_municipio cotas[MAX_MUNICIPIOS + 1];
    bool           entregue[MAX_MUNICIPIOS + 1];
    memcpy(cotas, E.cotas, sizeof cotas);
    memcpy(entregue, E.cota_entregue, sizeof entregue);
    int           n_aj = E.n_aj_mes;
    ajuste_texto *aj   = xmalloc(sizeof *aj * (size_t)(n_aj ? n_aj : 1));
    if (n_aj > 0) memcpy(aj, E.aj_mes, sizeof *aj * (size_t)n_aj);
    pthread_mutex_unlock(&E.mtx);

    int falhas = 0;
    for (int mu = 1; mu <= E.e->n_municipios; mu++) {
        if (entregue[mu]) continue;
        /* junta os motivos dos ajustes deste município (aparecem no histórico dele) */
        char motivos[64][200];
        int  k = 0;
        for (int i = 0; i < n_aj && k < 64; i++)
            if (aj[i].a.municipio == mu) copiar(motivos[k++], sizeof motivos[0], aj[i].motivo);
        int rc = stub_municipio_receber_cota(E.ie, mu, mes, cotas[mu].cota[TIPO_VACINA],
                                             cotas[mu].cota[TIPO_CONSULTA], k, motivos);
        if (rc == RPC_OK) {
            pthread_mutex_lock(&E.mtx);
            if (E.mes == mes) { /* só marca se o mês não virou no meio */
                E.cota_entregue[mu] = true;
                salvar();
            }
            pthread_mutex_unlock(&E.mtx);
        } else {
            falhas++;
        }
    }
    free(aj);
    return falhas;
}

static void *thread_entregar_cotas(void *arg)
{
    (void)arg;
    for (;;) {
        plat_dormir_ms(3000);
        bool falta = false;
        pthread_mutex_lock(&E.mtx);
        for (int mu = 1; mu <= E.e->n_municipios; mu++)
            if (!E.cota_entregue[mu]) falta = true;
        if (E.distribuindo) falta = false; /* a virada ainda está entregando; não duplica */
        pthread_mutex_unlock(&E.mtx);
        if (falta && entregar_cotas() == 0)
            log_msg(L_OK, "Cotas atrasadas entregues: todos os municípios estão com a cota do mês");
    }
    return NULL;
}

static void sock_distribuir_cotas(sock_t s, const msg_t *q)
{
    int mes   = (int)msg_get_int(q, "mes", 0);
    int n_fed = (int)msg_get_int(q, "n", 0);
    int nmun  = E.e->n_municipios;
    /* cota base de cada município: quem decide é o Federal */
    int base[N_TIPOS];
    base[TIPO_VACINA]   = (int)msg_get_int(q, "cota_vacina", CFG.cota[TIPO_VACINA]);
    base[TIPO_CONSULTA] = (int)msg_get_int(q, "cota_consulta", CFG.cota[TIPO_CONSULTA]);

    log_msg(L_COTA, "Mês %d: lote do Federal = %lld vacinas e %lld consultas (%d ajustes interestaduais)",
            mes, msg_get_int(q, "vacina_total", 0), msg_get_int(q, "consulta_total", 0), n_fed);

    msg_t r;
    msg_init(&r);
    pthread_mutex_lock(&E.mtx);
    if (mes <= E.mes) {
        /* lote repetido (o Federal não recebeu nosso OK e mandou de novo) */
        pthread_mutex_unlock(&E.mtx);
        log_msg(L_AVISO, "Lote do mês %d já tinha sido aplicado; respondendo OK sem aplicar de novo", mes);
        msg_set(&r, "tipo", "OK");
        msg_enviar(s, &r);
        msg_free(&r);
        return;
    }

    ajuste_texto *aj = NULL;
    int           n_aj = 0, cap_aj = 0;

    /* 1) ajustes interestaduais vindos do Federal (já dizem o município exato) */
    for (int i = 0; i < n_fed; i++) {
        /* "lote" = mês em que o Federal mandou este ajuste pela primeira vez.
         * Se esse mês já foi aplicado aqui, o ajuste é repetido: ignora. */
        int lote = (int)msg_get_item_int(q, "aj", i, "lote", 0);
        if (lote > 0 && lote <= E.mes) {
            log_msg(L_AVISO, "Ajuste repetido do lote %d ignorado: %s", lote, msg_get_item(q, "aj", i, "motivo", ""));
            continue;
        }
        aj = garantir_espaco(aj, n_aj, &cap_aj, sizeof *aj);
        ajuste_texto *x = &aj[n_aj++];
        x->a.municipio = (int)msg_get_item_int(q, "aj", i, "municipio", 0);
        x->a.tipo      = tipo_de_texto(msg_get_item(q, "aj", i, "tipo", ""));
        x->a.delta     = (int)msg_get_item_int(q, "aj", i, "delta", 0);
        copiar(x->motivo, sizeof x->motivo, msg_get_item(q, "aj", i, "motivo", ""));
    }

    int internas = E.n_pint;
    /* 2) compensações internas (resolvidas aqui, sem o Federal) */
    for (int i = 0; i < E.n_pint; i++) {
        const pendencia_t *p = &E.pint[i];
        char idf[48];
        id_formatar(p->id, idf, sizeof idf);
        const municipio_info *mo = municipio_info_de(E.ie, p->mun_origem);
        const municipio_info *ma = municipio_info_de(E.ie, p->mun_atendeu);

        /* -1 para o município de origem do cidadão */
        aj = garantir_espaco(aj, n_aj, &cap_aj, sizeof *aj);
        ajuste_texto *x = &aj[n_aj++];
        x->a.municipio = p->mun_origem;
        x->a.tipo      = p->tipo;
        x->a.delta     = -1;
        snprintf(x->motivo, sizeof x->motivo, "-1 %s: cidadão %s foi atendido em %s/%s (mês %d)",
                 tipo_nome(p->tipo), idf, ma ? ma->nome : "?", E.e->sigla, p->mes);

        /* +1 para o município que atendeu */
        aj = garantir_espaco(aj, n_aj, &cap_aj, sizeof *aj);
        x = &aj[n_aj++];
        x->a.municipio = p->mun_atendeu;
        x->a.tipo      = p->tipo;
        x->a.delta     = +1;
        snprintf(x->motivo, sizeof x->motivo, "+1 %s: atendeu cidadão %s de %s/%s (mês %d)",
                 tipo_nome(p->tipo), idf, mo ? mo->nome : "?", E.e->sigla, p->mes);
    }

    /* cotas_calcular() recebe só a parte numérica dos ajustes */
    cota_ajuste *simples = xmalloc(sizeof *simples * (size_t)(n_aj ? n_aj : 1));
    for (int i = 0; i < n_aj; i++) simples[i] = aj[i].a;
    cotas_calcular(nmun, base, simples, n_aj, E.cotas);
    free(simples);

    int distribuido[N_TIPOS] = { 0, 0 };
    for (int mu = 1; mu <= nmun; mu++) {
        distribuido[TIPO_VACINA] += E.cotas[mu].cota[TIPO_VACINA];
        distribuido[TIPO_CONSULTA] += E.cotas[mu].cota[TIPO_CONSULTA];
        E.cota_entregue[mu] = false;
    }
    E.n_pint = 0;
    E.mes    = mes;
    esquecer_eventos_antigos(mes);
    free(E.aj_mes); /* troca os ajustes do mês anterior pelos deste mês */
    E.aj_mes   = aj;
    E.n_aj_mes = n_aj;
    E.distribuindo = true;
    salvar();
    pthread_mutex_unlock(&E.mtx);

    /* Responde ao Federal já aqui, logo depois de gravar. Se respondesse só
     * depois de falar com os 10 municípios, o Federal poderia desistir de
     * esperar e mandar os mesmos ajustes de novo no mês seguinte. */
    msg_set(&r, "tipo", "OK");
    msg_set_int(&r, "distribuido_vacina", distribuido[TIPO_VACINA]);
    msg_set_int(&r, "distribuido_consulta", distribuido[TIPO_CONSULTA]);
    msg_set_int(&r, "compensacoes_internas", internas);
    msg_enviar(s, &r);
    msg_free(&r);

    log_msg(L_COTA, "Compensações internas aplicadas: %d. Distribuindo aos %d municípios via RPC...", internas, nmun);
    int falhas = entregar_cotas();
    pthread_mutex_lock(&E.mtx);
    E.distribuindo = false;
    pthread_mutex_unlock(&E.mtx);
    if (falhas > 0)
        log_msg(L_AVISO, "Mês %d: %d município(s) fora do ar; a cota deles será reenviada quando voltarem", mes, falhas);
    else
        log_msg(L_OK, "Mês %d distribuído: %d vacinas e %d consultas", mes, distribuido[TIPO_VACINA],
                distribuido[TIPO_CONSULTA]);
}

static void tratar_socket(sock_t s)
{
    msg_t q;
    msg_init(&q);
    if (msg_receber(s, &q) == 0) {
        const char *tipo = msg_get_str(&q, "tipo", "");
        log_msg(L_SOCKET, "<- FEDERAL  %s", tipo);
        if (strcmp(tipo, "CONSULTAR_PENDENCIAS") == 0) {
            sock_consultar_pendencias(s, &q);
        } else if (strcmp(tipo, "DISTRIBUIR_COTAS") == 0) {
            sock_distribuir_cotas(s, &q);
        } else if (strcmp(tipo, "VALIDAR_CIDADAO") == 0) {
            msg_t r;
            msg_init(&r);
            msg_set(&r, "tipo", "RESULTADO_VALIDACAO");
            validar_local(msg_get_str(&q, "id", ""), msg_get_str(&q, "cpf", ""), &r);
            msg_enviar(s, &r);
            msg_free(&r);
        } else {
            msg_t r;
            msg_init(&r);
            msg_set(&r, "tipo", "ERRO");
            msg_setf(&r, "mensagem", "tipo desconhecido: %s", tipo);
            msg_enviar(s, &r);
            msg_free(&r);
        }
    }
    msg_free(&q);
}

/* Avisa o Federal que este estado está no ar (tenta até conseguir). */
static void *thread_registrar(void *arg)
{
    (void)arg;
    msg_t q, r;
    msg_init(&q);
    msg_init(&r);
    msg_set(&q, "tipo", "REGISTRAR_ESTADO");
    msg_set(&q, "uf", E.e->sigla);
    msg_set_int(&q, "codigo", E.e->codigo);
    msg_set_int(&q, "municipios", E.e->n_municipios);
    for (int tentativa = 0; tentativa < 120; tentativa++) {
        if (socket_requisicao("FEDERAL", CFG.federal.host, CFG.federal.porta, &q, &r, 3000) == 0) {
            log_msg(L_OK, "Registrado no Federal (mês atual da federação: %lld)", msg_get_int(&r, "mes", 0));
            break;
        }
        plat_dormir_ms(1000);
    }
    msg_free(&q);
    msg_free(&r);
    return NULL;
}

int main(int argc, char **argv)
{
    plat_preparar_console();
    if (argc < 2) {
        fprintf(stderr, "Uso: estado <UF> [--limpar] [--quieto]\n");
        return 1;
    }
    bool limpar = false, quieto = false;
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--limpar") == 0) limpar = true;
        if (strcmp(argv[i], "--quieto") == 0) quieto = true;
    }
    plat_ir_para_raiz_do_projeto();
    config_carregar();
    net_iniciar();

    E.ie = estado_indice_por_sigla(argv[1]);
    if (E.ie < 0) {
        fprintf(stderr, "Estado inválido: %s\n", argv[1]);
        return 1;
    }
    E.e = &ESTADOS[E.ie];
    pthread_mutex_init(&E.mtx, NULL);
    nome_estado(E.ie, E.nome, sizeof E.nome);

    plat_criar_pasta("dados");
    plat_criar_pasta("logs");
    char arq_log[128];
    snprintf(arq_log, sizeof arq_log, "logs/ESTADO-%s.log", E.e->sigla);
    snprintf(E.arq_estado, sizeof E.arq_estado, "dados/estado_%s.txt", E.e->sigla);
    snprintf(E.arq_cadastro, sizeof E.arq_cadastro, "dados/cadastro_%s.txt", E.e->sigla);
    log_iniciar(E.nome, !quieto, arq_log, limpar);
    rpc_definir_identidade(E.nome);

    if (limpar) {
        plat_remover(E.arq_estado);
        plat_remover(E.arq_cadastro);
    }
    /* antes do primeiro mês não há cota para entregar */
    for (int mu = 1; mu <= E.e->n_municipios; mu++) E.cota_entregue[mu] = true;
    pthread_mutex_lock(&E.mtx);
    carregar_ou_gerar_cadastro();
    carregar_estado();
    pthread_mutex_unlock(&E.mtx);

    if (rpc_servidor_iniciar(CFG.escuta, CFG.estado_rpc[E.ie].porta, despachar) != 0) {
        log_msg(L_ERRO, "Não foi possível abrir a porta RPC %d", CFG.estado_rpc[E.ie].porta);
        return 1;
    }
    if (net_servidor_iniciar(CFG.escuta, CFG.estado_socket[E.ie].porta, tratar_socket) != 0) {
        log_msg(L_ERRO, "Não foi possível abrir a porta Socket %d", CFG.estado_socket[E.ie].porta);
        return 1;
    }
    log_msg(L_OK, "%s (%s) no ar | Socket porta %d (Federal) | RPC porta %d (municípios) | %d municípios",
            E.e->nome, E.e->sigla, CFG.estado_socket[E.ie].porta, CFG.estado_rpc[E.ie].porta, E.e->n_municipios);
    plat_thread(thread_registrar, NULL);
    plat_thread(thread_entregar_cotas, NULL);

    for (;;) plat_dormir_ms(60000);
    return 0;
}
