/*
 * testes.c - Testes automatizados das partes do sistema.
 *
 *   - ID de 64 bits (empacotamento, máscaras, limites)
 *   - CPF (dígitos verificadores)
 *   - mensagens (serialização, caracteres especiais, arquivo)
 *   - regra de compensação de cotas (interna, interestadual, dívida, conservação)
 *   - grafo / Dijkstra
 *   - transporte por Socket TCP, RPC (stub + dispatcher) e IPC
 *
 * O teste do sistema completo (23 processos) é a própria demo:
 *   testar.bat roda este programa e depois "demo --quieto".
 */
#include "comum/config.h"
#include "comum/cotas.h"
#include "comum/grafo.h"
#include "comum/ids.h"
#include "comum/ipc.h"
#include "comum/log.h"
#include "comum/msg.h"
#include "comum/rpc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int  total, falhas;
static bool cores;

#define CHECAR(cond, desc)                                                                          \
    do {                                                                                            \
        total++;                                                                                    \
        if (cond) printf("  %s[ OK ]%s %s\n", cores ? "\x1b[32m" : "", cores ? "\x1b[0m" : "", desc); \
        else {                                                                                      \
            falhas++;                                                                               \
            printf("  %s[FALHOU]%s %s  (%s:%d)\n", cores ? "\x1b[1;31m" : "", cores ? "\x1b[0m" : "", \
                   desc, __FILE__, __LINE__);                                                       \
        }                                                                                           \
    } while (0)

/* ------------------------------------------------------------------ ID */
static void teste_ids(void)
{
    printf("\nID de 64 bits\n");
    uint64_t id;
    CHECAR(id_codificar(12345, 11, 2, &id) == 0, "codifica cidadão=12345, estado=11 (MG), município=2");
    CHECAR(id == ((12345ull << 21) | (11ull << 16) | 2ull), "layout ID > E > M (43 | 5 | 16 bits)");
    id_partes p = id_decodificar(id);
    CHECAR(p.cidadao == 12345 && p.estado == 11 && p.municipio == 2, "decodifica de volta os três campos");

    uint64_t max;
    CHECAR(id_codificar(ID_MASCARA_CIDADAO, 31, 65535, &max) == 0 && max == UINT64_MAX, "valores máximos ocupam os 64 bits");
    p = id_decodificar(max);
    CHECAR(p.cidadao == ID_MASCARA_CIDADAO && p.estado == 31 && p.municipio == 65535, "valores máximos voltam intactos");

    CHECAR(id_codificar(1ull << 43, 1, 1, &id) != 0, "rejeita cidadão com mais de 43 bits");
    CHECAR(id_codificar(1, 32, 1, &id) != 0, "rejeita estado com mais de 5 bits");
    CHECAR(id_codificar(1, 1, 65536, &id) != 0, "rejeita município com mais de 16 bits");

    uint64_t a, b;
    id_codificar(5, 9, 5, &a);  /* GO-05 */
    id_codificar(5, 11, 5, &b); /* MG-05 */
    CHECAR(a != b, "mesmo número de município em estados diferentes gera IDs diferentes");

    char txt[48];
    id_codificar(7, 9, 8, &id);
    id_formatar(id, txt, sizeof txt);
    CHECAR(strcmp(txt, "7>9>8") == 0, "formatação ID>E>M");

    uint64_t lido;
    CHECAR(id_de_texto("18446744073709551615", &lido) == 0 && lido == UINT64_MAX, "lê ID de 64 bits em texto (sem limite de 32 bits)");
    CHECAR(id_de_texto("12a", &lido) != 0 && id_de_texto("", &lido) != 0 && id_de_texto("-5", &lido) != 0,
           "rejeita textos que não são número");
}

/* ------------------------------------------------------------------ CPF */
static void teste_cpf(void)
{
    printf("\nCPF\n");
    CHECAR(cpf_valido("529.982.247-25"), "CPF válido conhecido é aceito");
    CHECAR(!cpf_valido("529.982.247-26"), "dígito verificador errado é rejeitado");
    CHECAR(!cpf_valido("111.111.111-11"), "dígitos todos iguais são rejeitados");
    CHECAR(!cpf_valido("123"), "tamanho errado é rejeitado");
    bool todos = true;
    for (uint64_t s = 1; s < 500; s++) {
        char c[12];
        cpf_gerar(s, c);
        if (!cpf_valido(c)) todos = false;
    }
    CHECAR(todos, "CPFs gerados para os cadastros fictícios são válidos");
    char a[12], b[12];
    cpf_gerar(42, a);
    cpf_gerar(42, b);
    CHECAR(strcmp(a, b) == 0, "geração é reproduzível (mesma semente, mesmo CPF)");
}

/* ------------------------------------------------------------------ mensagens */
static void teste_msg(void)
{
    printf("\nMensagens (formato chave=valor)\n");
    msg_t m, n;
    msg_init(&m);
    msg_init(&n);
    msg_set(&m, "tipo", "COM_PENDENCIAS");
    msg_set(&m, "texto", "linha1\nlinha2 \\ barra = igual");
    msg_set_u64(&m, "id", UINT64_MAX);
    msg_set_item(&m, "aj", 0, "motivo", "Goiânia");
    size_t tam;
    char  *s = msg_serializar(&m, &tam);
    msg_desserializar(&n, s, tam);
    free(s);
    CHECAR(strcmp(msg_get_str(&n, "tipo", ""), "COM_PENDENCIAS") == 0, "campo simples");
    CHECAR(strcmp(msg_get_str(&n, "texto", ""), "linha1\nlinha2 \\ barra = igual") == 0, "quebra de linha, barra e '=' sobrevivem");
    CHECAR(msg_get_u64(&n, "id", 0) == UINT64_MAX, "inteiro de 64 bits sem perda");
    CHECAR(strcmp(msg_get_item(&n, "aj", 0, "motivo", ""), "Goiânia") == 0, "listas e acentos (UTF-8)");
    msg_set(&n, "tipo", "LIMPO");
    CHECAR(strcmp(msg_get_str(&n, "tipo", ""), "LIMPO") == 0 && n.n == m.n, "msg_set substitui sem duplicar");
    CHECAR(msg_get(&n, "nao_existe") == NULL && msg_get_int(&n, "nao_existe", 7) == 7, "campo ausente usa o padrão");

    plat_criar_pasta("dados");
    CHECAR(msg_salvar_arquivo(&m, "dados/_teste.txt") == 0, "grava em arquivo");
    msg_limpar(&n);
    CHECAR(msg_carregar_arquivo(&n, "dados/_teste.txt") == 0 &&
               strcmp(msg_get_str(&n, "texto", ""), "linha1\nlinha2 \\ barra = igual") == 0,
           "lê de volta do arquivo");
    plat_remover("dados/_teste.txt");
    msg_free(&m);
    msg_free(&n);
}

/* ------------------------------------------------------------------ cotas */
static cota_municipio zerado(void)
{
    cota_municipio c;
    memset(&c, 0, sizeof c);
    return c;
}

static void teste_cotas(void)
{
    printf("\nCompensação de cotas\n");
    int            base[N_TIPOS] = { 50, 50 };
    cota_municipio mun[MAX_MUNICIPIOS + 1];
    for (int i = 0; i <= MAX_MUNICIPIOS; i++) mun[i] = zerado();

    cotas_calcular(10, base, NULL, 0, mun);
    bool todos50 = true;
    for (int m = 1; m <= 10; m++)
        if (mun[m].cota[0] != 50 || mun[m].cota[1] != 50) todos50 = false;
    CHECAR(todos50, "sem ajustes: todos recebem 50/50");

    cota_ajuste aj[] = { { 1, TIPO_VACINA, -1 }, { 2, TIPO_VACINA, +1 } }; /* Uberlândia -1, Araguari +1 */
    cotas_calcular(10, base, aj, 2, mun);
    CHECAR(mun[1].cota[TIPO_VACINA] == 49 && mun[2].cota[TIPO_VACINA] == 51, "compensação: origem 49, quem atendeu 51");
    CHECAR(mun[1].cota[TIPO_CONSULTA] == 50 && mun[2].cota[TIPO_CONSULTA] == 50, "o outro tipo não é afetado");
    int soma = 0;
    for (int m = 1; m <= 10; m++) soma += mun[m].cota[TIPO_VACINA];
    CHECAR(soma == 500, "total do estado conservado (500)");

    /* município de origem com mais descontos do que a cota: vira dívida */
    for (int i = 0; i <= MAX_MUNICIPIOS; i++) mun[i] = zerado();
    cota_ajuste muitos[120];
    for (int i = 0; i < 60; i++) {
        muitos[2 * i]     = (cota_ajuste){ 3, TIPO_CONSULTA, -1 };
        muitos[2 * i + 1] = (cota_ajuste){ 4, TIPO_CONSULTA, +1 };
    }
    cotas_calcular(10, base, muitos, 120, mun);
    CHECAR(mun[3].cota[TIPO_CONSULTA] == 0 && mun[3].divida[TIPO_CONSULTA] == 10, "60 descontos em cota 50: recebe 0, dívida 10");
    CHECAR(mun[4].cota[TIPO_CONSULTA] == 110, "quem atendeu recebe 50 + 60 = 110");
    cotas_calcular(10, base, NULL, 0, mun);
    CHECAR(mun[3].cota[TIPO_CONSULTA] == 40 && mun[3].divida[TIPO_CONSULTA] == 0, "no mês seguinte a dívida é quitada: 50 - 10 = 40");

    cota_ajuste invalidos[] = { { 0, TIPO_VACINA, -1 }, { 11, TIPO_VACINA, -1 }, { 1, 7, -1 } };
    for (int i = 0; i <= MAX_MUNICIPIOS; i++) mun[i] = zerado();
    cotas_calcular(10, base, invalidos, 3, mun);
    CHECAR(mun[1].cota[TIPO_VACINA] == 50, "ajustes com município/tipo inválido são ignorados");
}

/* ------------------------------------------------------------------ grafo */
static void teste_grafo(void)
{
    printf("\nGrafo de rotas (Dijkstra)\n");
    int mg = estado_indice_por_sigla("MG"), go = estado_indice_por_sigla("GO");
    int dist[MAX_MUNICIPIOS + 1], ant[MAX_MUNICIPIOS + 1], rota[MAX_MUNICIPIOS + 1];

    grafo_dijkstra(&ESTADOS[mg], 2, dist, ant); /* a partir de Araguari */
    CHECAR(dist[1] == 35, "Araguari -> Uberlândia = 35 km");
    CHECAR(dist[3] == 140, "Araguari -> Uberaba = 140 km (passando por Uberlândia)");
    int n = grafo_rota(ant, 2, 3, rota, MAX_MUNICIPIOS + 1);
    CHECAR(n == 3 && rota[0] == 2 && rota[1] == 1 && rota[2] == 3, "rota Araguari -> Uberlândia -> Uberaba");
    bool conexo = true;
    for (int v = 1; v <= ESTADOS[mg].n_municipios; v++)
        if (dist[v] >= GRAFO_INFINITO) conexo = false;
    CHECAR(conexo, "todos os municípios de MG são alcançáveis");

    grafo_dijkstra(&ESTADOS[go], 1, dist, ant);
    conexo = true;
    for (int v = 1; v <= ESTADOS[go].n_municipios; v++)
        if (dist[v] >= GRAFO_INFINITO) conexo = false;
    CHECAR(conexo, "todos os municípios de GO são alcançáveis");
    CHECAR(grafo_rota(ant, 1, 1, rota, MAX_MUNICIPIOS + 1) == 1, "rota de um município para ele mesmo tem 1 vértice");

    const municipio_info *araguari = municipio_info_de(mg, 2);
    CHECAR(!municipio_oferece(araguari, TIPO_CONSULTA, "cardiologia") && municipio_oferece(araguari, TIPO_VACINA, "gripe"),
           "catálogo: Araguari não tem cardiologia, mas vacina gripe");
}

/* ------------------------------------------------------------------ rede */
static void eco(sock_t s, void *ctx)
{
    (void)ctx;
    msg_t m;
    msg_init(&m);
    if (msg_receber(s, &m) == 0) {
        msg_set(&m, "resposta", "sim");
        msg_enviar(s, &m);
    }
    msg_free(&m);
}

static int rpc_somar(const msg_t *a, msg_t *r)
{
    msg_set_int(r, "soma", msg_get_int(a, "x", 0) + msg_get_int(a, "y", 0));
    return 0;
}

static int rpc_falhar(const msg_t *a, msg_t *r)
{
    (void)a;
    msg_set(r, "rpc.erro", "falha proposital");
    return -1;
}

static const rpc_procedimento TABELA[] = { { "teste.somar", rpc_somar }, { "teste.falhar", rpc_falhar }, { NULL, NULL } };

static void *servidor_ipc(void *arg)
{
    ipc_servidor *s = arg;
    ipc_conexao  *c = ipc_servidor_aceitar(s);
    if (!c) return NULL;
    msg_t m;
    msg_init(&m);
    while (ipc_receber(c, &m) == 0) {
        msg_set(&m, "eco", "1");
        if (ipc_enviar(c, &m) != 0) break;
    }
    msg_free(&m);
    ipc_fechar(c);
    return NULL;
}

static void teste_rede(void)
{
    printf("\nSocket TCP, RPC e IPC\n");
    int base = 19000 + (plat_pid() % 500) * 2;

    CHECAR(net_servidor_iniciar("127.0.0.1", base, eco, NULL) == 0, "servidor Socket TCP abre a porta");
    sock_t s = net_conectar("127.0.0.1", base, 2000);
    msg_t  q, r;
    msg_init(&q);
    msg_init(&r);
    char grande[3000];
    memset(grande, 'x', sizeof grande - 1);
    grande[sizeof grande - 1] = '\0';
    msg_set(&q, "tipo", "CONSULTAR_PENDENCIAS");
    msg_set(&q, "carga", grande);
    bool ok = s != SOCK_INVALIDO && msg_enviar(s, &q) == 0 && msg_receber(s, &r) == 0;
    CHECAR(ok && strcmp(msg_get_str(&r, "resposta", ""), "sim") == 0 && strlen(msg_get_str(&r, "carga", "")) == 2999,
           "mensagem com quadro de tamanho atravessa o socket inteira");
    net_fechar(s);
    CHECAR(net_conectar("127.0.0.1", base + 1, 500) == SOCK_INVALIDO, "conectar em porta sem servidor falha rápido (sem travar)");

    CHECAR(rpc_servidor_iniciar("127.0.0.1", base + 1, TABELA) == 0, "servidor RPC registra a tabela de procedimentos");
    msg_limpar(&q);
    msg_set_int(&q, "x", 40);
    msg_set_int(&q, "y", 2);
    int rc = rpc_chamar_silencioso("127.0.0.1", base + 1, "teste.somar", &q, &r, 3000);
    CHECAR(rc == RPC_OK && msg_get_int(&r, "soma", 0) == 42, "RPC: teste.somar(40, 2) = 42");
    rc = rpc_chamar_silencioso("127.0.0.1", base + 1, "teste.falhar", &q, &r, 3000);
    CHECAR(rc == RPC_ERRO_REMOTO && strcmp(msg_get_str(&r, "rpc.erro", ""), "falha proposital") == 0, "RPC: erro remoto chega ao cliente");
    rc = rpc_chamar_silencioso("127.0.0.1", base + 1, "teste.nao_existe", &q, &r, 3000);
    CHECAR(rc == RPC_ERRO_REMOTO, "RPC: procedimento desconhecido é recusado");
    rc = rpc_chamar_silencioso("127.0.0.1", base - 1, "teste.somar", &q, &r, 1000);
    CHECAR(rc == RPC_FALHA_REDE, "RPC: servidor fora do ar = falha de rede");

    char nome[64];
    snprintf(nome, sizeof nome, "sus_teste_%d", plat_pid());
    ipc_servidor *srv = ipc_servidor_criar(nome);
    CHECAR(srv != NULL, "servidor IPC criado");
    if (srv) {
        plat_thread(servidor_ipc, srv);
        ipc_conexao *c = ipc_conectar(nome, 3000);
        msg_limpar(&q);
        msg_set(&q, "tipo", "ATENDER");
        ok = c && ipc_enviar(c, &q) == 0 && ipc_receber(c, &r) == 0 && strcmp(msg_get_str(&r, "eco", ""), "1") == 0;
        msg_set(&q, "tipo", "ESTOQUE");
        ok = ok && ipc_enviar(c, &q) == 0 && ipc_receber(c, &r) == 0 && strcmp(msg_get_str(&r, "tipo", ""), "ESTOQUE") == 0;
        CHECAR(ok, "IPC: dois pedidos e duas respostas na mesma conexão");
        ipc_fechar(c);
    }
    CHECAR(ipc_conectar("sus_nao_existe_xyz", 300) == NULL, "IPC: canal inexistente falha após o tempo limite");
    msg_free(&q);
    msg_free(&r);
}

int main(void)
{
    plat_preparar_console();
    cores = plat_eh_terminal();
    plat_ir_para_raiz_do_projeto();
    config_carregar();
    net_iniciar();
    log_iniciar("TESTES", COR_DEMO, false, NULL, false);
    printf("==== Testes automatizados - SUS Distribuído ====\n");
    teste_ids();
    teste_cpf();
    teste_msg();
    teste_cotas();
    teste_grafo();
    teste_rede();
    printf("\n==== %d de %d testes passaram ====\n", total - falhas, total);
    return falhas == 0 ? 0 : 1;
}
