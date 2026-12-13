/*
 * demo.c - Demonstração automática (e teste de integração) do sistema.
 *
 * Sobe 23 processos (1 Federal + 2 Estados + 20 Municípios) e executa um
 * roteiro com todos os casos do trabalho, conferindo os números ao final
 * de cada passo.
 *
 * Uso:  demo [--pausar] [--quieto] [--manter]
 *   --pausar  espera ENTER entre os casos (bom para apresentar)
 *   --quieto  não mostra os logs dos processos (ficam em logs/)
 *   --manter  deixa o sistema no ar no final (para usar cidadao/painel)
 *   --subir   apenas sobe o sistema, distribui o mês 1 e espera ENTER
 *
 * Código de saída: 0 se todas as conferências passaram, 1 caso contrário.
 */
#include "comum/acesso.h"
#include "comum/ids.h"
#include "comum/ipc.h"
#include "comum/log.h"
#include "comum/processo.h"
#include "comum/rpc.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define N_PROC_MAX (1 + MAX_ESTADOS + MAX_ESTADOS * MAX_MUNICIPIOS)

#define FORA_DO_AR (-9999) /* estoque() devolve isto quando o município não responde */

static processo_t procs[N_PROC_MAX];
static bool       opt_pausar, opt_quieto, opt_manter, opt_subir;
static int        verificacoes, falhas;
static int        GO, MG;

/* ------------------------------------------------------------ tela */

static void titulo(const char *fmt, ...)
{
    char t[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(t, sizeof t, fmt, ap);
    va_end(ap);
    plat_dormir_ms(250); /* deixa os logs dos processos terminarem de aparecer */
    printf("\n==============================================================================\n");
    printf("  %s\n", t);
    printf("==============================================================================\n");
    fflush(stdout);
}

static void narrar(const char *fmt, ...)
{
    char t[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(t, sizeof t, fmt, ap);
    va_end(ap);
    printf("  >> %s\n", t);
    fflush(stdout);
}

/* Confere um resultado esperado e conta as falhas (a demo também serve de teste). */
static void conferir(bool ok, const char *fmt, ...)
{
    char t[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(t, sizeof t, fmt, ap);
    va_end(ap);
    verificacoes++;
    if (ok) {
        printf("     [ OK ] %s\n", t);
    } else {
        falhas++;
        printf("     [FALHOU] %s\n", t);
    }
    fflush(stdout);
}

static void pausa(void)
{
    if (!opt_pausar) return;
    printf("\n  [ENTER para continuar]");
    fflush(stdout);
    int c;
    while ((c = getchar()) != '\n' && c != EOF) {}
}

static void mostrar_resposta(const msg_t *r)
{
    plat_dormir_ms(150);
    printf("     resposta ao cidadão: %s - %s\n", msg_get_str(r, "status", "?"), msg_get_str(r, "mensagem", ""));
    fflush(stdout);
}

/* ------------------------------------------------------------ processos */

static int indice_municipio(int ie, int m) { return 1 + N_ESTADOS + ie * MAX_MUNICIPIOS + (m - 1); }

static void iniciar(int indice, const char *prog, const char *a1, const char *a2, bool limpar)
{
    const char *args[6];
    int n = 0;
    if (a1) args[n++] = a1;
    if (a2) args[n++] = a2;
    if (limpar) args[n++] = "--limpar";
    if (opt_quieto) args[n++] = "--quieto";
    args[n] = NULL;
    if (processo_iniciar(&procs[indice], prog, args) != 0) {
        fprintf(stderr, "Não foi possível iniciar bin/%s%s. Rode compilar.bat antes.\n", prog, SUS_EXE);
        exit(2);
    }
}

static void iniciar_municipio(int ie, int m, bool limpar)
{
    char cod[16];
    snprintf(cod, sizeof cod, "%d", m);
    iniciar(indice_municipio(ie, m), "municipio", ESTADOS[ie].sigla, cod, limpar);
}

static bool esperar_porta(const char *host, int porta, int timeout_ms)
{
    int64_t fim = plat_agora_ms() + timeout_ms;
    while (plat_agora_ms() < fim) {
        if (net_porta_ativa(host, porta)) return true;
        plat_dormir_ms(100);
    }
    return false;
}

static bool esperar_municipio(int ie, int m)
{
    endereco_t e = config_municipio(ie, m);
    if (!esperar_porta(e.host, e.porta, 15000)) return false;
    char pipe[64];
    config_nome_pipe(ie, m, pipe, sizeof pipe);
    ipc_conexao *c = ipc_conectar(pipe, 5000);
    if (!c) return false;
    ipc_fechar(c);
    return true;
}

static void encerrar_tudo(void)
{
    for (int i = N_PROC_MAX - 1; i >= 0; i--) processo_encerrar(&procs[i]);
}

/* ------------------------------------------------------------ consultas */

typedef struct {
    char id[24];
    char cpf[12];
    char nome[64];
    char idf[48];
} cidadao_demo;

static bool pegar_cidadao(int ie, int m, int k, cidadao_demo *c)
{
    msg_t r;
    msg_init(&r);
    bool ok = acesso_listar_cidadaos(ie, m, &r) == 0 && msg_get_int(&r, "n", 0) > k;
    if (ok) {
        copiar(c->id, sizeof c->id, msg_get_item(&r, "c", k, "id", ""));
        copiar(c->cpf, sizeof c->cpf, msg_get_item(&r, "c", k, "cpf", ""));
        copiar(c->nome, sizeof c->nome, msg_get_item(&r, "c", k, "nome", ""));
        uint64_t id = 0;
        id_de_texto(c->id, &id);
        id_formatar(id, c->idf, sizeof c->idf);
    }
    msg_free(&r);
    return ok;
}

static int estoque(int ie, int m, int tipo)
{
    int e[N_TIPOS], mes;
    if (acesso_estoque(ie, m, &mes, e) != 0) return FORA_DO_AR;
    return e[tipo];
}

static void total_estado(int ie, int total[N_TIPOS])
{
    total[TIPO_VACINA]   = 0;
    total[TIPO_CONSULTA] = 0;
    for (int m = 1; m <= ESTADOS[ie].n_municipios; m++)
        for (int t = 0; t < N_TIPOS; t++) total[t] += estoque(ie, m, t);
}

static bool historico_contem(int ie, int m, const char *trecho)
{
    msg_t r;
    msg_init(&r);
    bool achou = false;
    if (acesso_historico(ie, m, &r) == 0) {
        int n = (int)msg_get_int(&r, "n", 0);
        for (int i = 0; i < n && !achou; i++)
            if (strstr(msg_get_item(&r, "h", i, "texto", ""), trecho)) achou = true;
    }
    msg_free(&r);
    return achou;
}

static const char *status_pendencias(const msg_t *ciclo, int ie)
{
    return msg_get_item(ciclo, "e", ie, "pendencias_status", "?");
}

/* Mostra a tabela de estoques marcando com "*" os dois municípios do passo. */
static void tabela(int ie1, int m1, int ie2, int m2)
{
    int die[2] = { ie1, ie2 };
    int dm[2]  = { m1, m2 };
    acesso_imprimir_estoques(die, dm, 2);
}

static void tabela_sem_destaque(void)
{
    acesso_imprimir_estoques(NULL, NULL, 0);
}

static bool virar_mes(msg_t *ciclo)
{
    narrar("Painel administrativo pede ao Federal: virar o mês (Socket ADMIN_VIRAR_MES)");
    bool ok = acesso_virar_mes(ciclo) == 0;
    /* O Estado responde ao Federal antes de mandar as cotas aos municípios,
     * então espera (até ~5 s) todos os municípios estarem no mês novo. */
    int novo = (int)msg_get_int(ciclo, "mes", 0);
    for (int tentativa = 0; ok && tentativa < 50; tentativa++) {
        bool todos_no_mes = true;
        for (int ie = 0; ie < N_ESTADOS; ie++)
            for (int m = 1; m <= ESTADOS[ie].n_municipios; m++) {
                int e[N_TIPOS], mes = 0;
                if (acesso_estoque(ie, m, &mes, e) == 0 && mes != novo) todos_no_mes = false;
            }
        if (todos_no_mes) break;
        plat_dormir_ms(100);
    }
    plat_dormir_ms(300);
    if (ok) acesso_imprimir_ciclo(ciclo);
    conferir(ok, "Federal executou o ciclo mensal");
    return ok;
}

static void conferir_total_nacional(void)
{
    int tg[N_TIPOS], tm[N_TIPOS];
    total_estado(GO, tg);
    total_estado(MG, tm);
    int esperado_v = CFG.cota[TIPO_VACINA] * (ESTADOS[GO].n_municipios + ESTADOS[MG].n_municipios);
    int esperado_c = CFG.cota[TIPO_CONSULTA] * (ESTADOS[GO].n_municipios + ESTADOS[MG].n_municipios);
    conferir(tg[0] + tm[0] == esperado_v && tg[1] + tm[1] == esperado_c,
             "Total nacional conservado: %d vacinas e %d consultas (nada criado nem perdido)",
             tg[0] + tm[0], tg[1] + tm[1]);
}

/* ------------------------------------------------------------ roteiro */

static void roteiro(void)
{
    msg_t r, ciclo;
    msg_init(&r);
    msg_init(&ciclo);
    const int ARAGUARI = 2, UBERLANDIA = 1, ITUMBIARA = 8, GOIANIA = 1;
    /* os números esperados vêm do rede.conf: se a cota mudar, a demo continua certa */
    const int CV     = CFG.cota[TIPO_VACINA];
    const int CC     = CFG.cota[TIPO_CONSULTA];
    const int TOT_GO_V = CV * ESTADOS[GO].n_municipios, TOT_GO_C = CC * ESTADOS[GO].n_municipios;
    const int TOT_MG_V = CV * ESTADOS[MG].n_municipios, TOT_MG_C = CC * ESTADOS[MG].n_municipios;

    /* ---------------------------------------------------------------- */
    titulo("PASSO 1 - Mês 1: distribuição inicial das cotas");
    narrar("Cada município deve receber %d vacinas e %d consultas; GO recebe %d e %d, MG recebe %d e %d.",
           CV, CC, TOT_GO_V, TOT_GO_C, TOT_MG_V, TOT_MG_C);
    virar_mes(&ciclo);
    tabela_sem_destaque();
    bool todos = true;
    for (int ie = 0; ie < N_ESTADOS; ie++)
        for (int m = 1; m <= ESTADOS[ie].n_municipios; m++)
            if (estoque(ie, m, TIPO_VACINA) != CV || estoque(ie, m, TIPO_CONSULTA) != CC) todos = false;
    conferir(todos, "Todos os municípios receberam %d vacinas e %d consultas", CV, CC);
    int t[N_TIPOS];
    total_estado(GO, t);
    conferir(t[TIPO_VACINA] == TOT_GO_V && t[TIPO_CONSULTA] == TOT_GO_C, "Goiás recebeu %d vacinas e %d consultas",
             TOT_GO_V, TOT_GO_C);
    total_estado(MG, t);
    conferir(t[TIPO_VACINA] == TOT_MG_V && t[TIPO_CONSULTA] == TOT_MG_C,
             "Minas Gerais recebeu %d vacinas e %d consultas", TOT_MG_V, TOT_MG_C);
    pausa();

    /* ---------------------------------------------------------------- */
    cidadao_demo araguari0, araguari1, uberlandia0, uberlandia1, itumbiara0;
    pegar_cidadao(MG, ARAGUARI, 0, &araguari0);
    pegar_cidadao(MG, ARAGUARI, 1, &araguari1);
    pegar_cidadao(MG, UBERLANDIA, 0, &uberlandia0);
    pegar_cidadao(MG, UBERLANDIA, 1, &uberlandia1);
    pegar_cidadao(GO, ITUMBIARA, 0, &itumbiara0);

    titulo("CASO 1 - Atendimento LOCAL (cidadão de Araguari vacinado em Araguari)");
    char cpf_fmt[16];
    cpf_formatar(araguari0.cpf, cpf_fmt);
    narrar("Cidadão: %s | ID %s (formato ID>E>M: %s) | CPF %s", araguari0.nome, araguari0.id, araguari0.idf, cpf_fmt);
    narrar("O cidadão fala com o município por IPC (%s).", ipc_mecanismo());
    acesso_atender(MG, ARAGUARI, araguari0.id, araguari0.cpf, TIPO_VACINA, "gripe", &r);
    mostrar_resposta(&r);
    conferir(strcmp(msg_get_str(&r, "status", ""), "ATENDIDO") == 0 && msg_get_int(&r, "local", 0) == 1,
             "Atendido como cidadão local");
    conferir(estoque(MG, ARAGUARI, TIPO_VACINA) == CV - 1, "Estoque de vacinas de Araguari caiu para %d", CV - 1);
    pausa();

    /* ---------------------------------------------------------------- */
    titulo("CASO 2 - Atendimento em OUTRO município do MESMO estado (compensação interna)");
    narrar("Cidadão de Uberlândia (%s, ID %s) se vacina em Araguari.", uberlandia0.nome, uberlandia0.idf);
    acesso_atender(MG, ARAGUARI, uberlandia0.id, uberlandia0.cpf, TIPO_VACINA, "covid19", &r);
    mostrar_resposta(&r);
    conferir(strcmp(msg_get_str(&r, "status", ""), "ATENDIDO") == 0 && msg_get_int(&r, "local", 1) == 0,
             "Atendido (acesso universal), identificado como cidadão de fora");
    conferir(estoque(MG, ARAGUARI, TIPO_VACINA) == CV - 2, "Araguari agora tem %d vacinas neste mês", CV - 2);
    conferir(historico_contem(MG, UBERLANDIA, uberlandia0.idf), "Uberlândia foi avisada do atendimento do seu cidadão");
    narrar("Virada para o mês 2: o ESTADO de MG compensa sozinho (o Federal não participa).");
    pausa();
    virar_mes(&ciclo);
    tabela(MG, UBERLANDIA, MG, ARAGUARI);
    conferir(strcmp(status_pendencias(&ciclo, MG), "LIMPO") == 0, "MG respondeu LIMPO ao Federal (pendência era interna)");
    conferir(strcmp(status_pendencias(&ciclo, GO), "LIMPO") == 0, "GO respondeu LIMPO ao Federal");
    conferir(estoque(MG, UBERLANDIA, TIPO_VACINA) == CV - 1, "Uberlândia (origem do cidadão) recebeu %d vacinas no mês 2", CV - 1);
    conferir(estoque(MG, ARAGUARI, TIPO_VACINA) == CV + 1, "Araguari (quem atendeu) recebeu %d vacinas no mês 2", CV + 1);
    total_estado(MG, t);
    conferir(t[TIPO_VACINA] == TOT_MG_V, "Total de MG continua %d vacinas (compensação interna não muda o total)", TOT_MG_V);
    pausa();

    /* ---------------------------------------------------------------- */
    titulo("CASO 3 - Atendimento de cidadão de OUTRO ESTADO (compensação interestadual)");
    narrar("Cidadão de Itumbiara/GO (%s, ID %s) faz consulta de cardiologia em Uberlândia/MG.", itumbiara0.nome, itumbiara0.idf);
    narrar("O cadastro dele está em GO: MG pede a validação ao Federal, que repassa a GO (Socket).");
    acesso_atender(MG, UBERLANDIA, itumbiara0.id, itumbiara0.cpf, TIPO_CONSULTA, "cardiologia", &r);
    mostrar_resposta(&r);
    conferir(strcmp(msg_get_str(&r, "status", ""), "ATENDIDO") == 0 && strlen(msg_get_str(&r, "cidadao_nome", "")) > 0,
             "Atendido e validado no cadastro de Goiás (via Federal)");
    conferir(estoque(MG, UBERLANDIA, TIPO_CONSULTA) == CC - 1, "Uberlândia agora tem %d consultas neste mês", CC - 1);
    narrar("Virada para o mês 3: o Federal pergunta as pendências a cada estado.");
    pausa();
    virar_mes(&ciclo);
    tabela(GO, ITUMBIARA, MG, UBERLANDIA);
    conferir(strcmp(status_pendencias(&ciclo, MG), "COM_PENDENCIAS") == 0 && msg_get_item_int(&ciclo, "e", MG, "pendencias_n", 0) == 1,
             "MG respondeu COM_PENDENCIAS (1 item adicional)");
    conferir(strcmp(status_pendencias(&ciclo, GO), "LIMPO") == 0, "GO respondeu LIMPO");
    conferir(estoque(GO, ITUMBIARA, TIPO_CONSULTA) == CC - 1, "Itumbiara/GO (origem) recebeu %d consultas no mês 3", CC - 1);
    conferir(estoque(MG, UBERLANDIA, TIPO_CONSULTA) == CC + 1, "Uberlândia/MG (quem atendeu) recebeu %d consultas no mês 3", CC + 1);
    conferir(msg_get_item_int(&ciclo, "e", GO, "consulta_total", 0) == TOT_GO_C - 1 &&
             msg_get_item_int(&ciclo, "e", MG, "consulta_total", 0) == TOT_MG_C + 1,
             "Lote do Federal: GO %d consultas, MG %d consultas", TOT_GO_C - 1, TOT_MG_C + 1);
    conferir(historico_contem(GO, ITUMBIARA, itumbiara0.idf), "Itumbiara/GO ficou sabendo pelo ajuste que veio com a cota");
    conferir_total_nacional();
    pausa();

    /* ---------------------------------------------------------------- */
    titulo("CASO 4 - Município NÃO oferece o serviço: o Estado indica o mais perto (grafo)");
    narrar("Cidadão de Araguari (%s) pede consulta de cardiologia em Araguari (não há cardiologista lá).", araguari1.nome);
    acesso_atender(MG, ARAGUARI, araguari1.id, araguari1.cpf, TIPO_CONSULTA, "cardiologia", &r);
    mostrar_resposta(&r);
    conferir(strcmp(msg_get_str(&r, "status", ""), "REDIRECIONADO") == 0 && msg_get_int(&r, "destino", 0) == UBERLANDIA,
             "Estado indicou Uberlândia, o município mais próximo com cardiologia");
    conferir(msg_get_int(&r, "distancia_km", 0) == 35, "Distância calculada pelo Dijkstra: 35 km");
    narrar("O cidadão vai até Uberlândia.");
    acesso_atender(MG, UBERLANDIA, araguari1.id, araguari1.cpf, TIPO_CONSULTA, "cardiologia", &r);
    mostrar_resposta(&r);
    conferir(strcmp(msg_get_str(&r, "status", ""), "ATENDIDO") == 0, "Atendido em Uberlândia");
    conferir(estoque(MG, UBERLANDIA, TIPO_CONSULTA) == CC, "Uberlândia: %d - 1 = %d consultas", CC + 1, CC);
    pausa();

    /* ---------------------------------------------------------------- */
    titulo("CASO 5 - Cadastro de um novo cidadão (identificação fica no Estado)");
    char cpf_novo[12];
    cpf_gerar(20261211, cpf_novo);
    narrar("Cadastrando 'Maria Teste da Silva' em Goiânia/GO, CPF %s.", cpf_novo);
    int rc = acesso_cadastrar(GO, GOIANIA, "Maria Teste da Silva", cpf_novo, &r);
    char id_novo[32];
    copiar(id_novo, sizeof id_novo, msg_get_str(&r, "id", ""));
    conferir(rc == 0 && *id_novo, "Cadastro feito: ID %s (%s)", id_novo, msg_get_str(&r, "id_formatado", "?"));
    rc = acesso_cadastrar(GO, GOIANIA, "Cópia", cpf_novo, &r);
    conferir(rc != 0, "CPF repetido é recusado (%s)", msg_get_str(&r, "rpc.erro", "?"));
    acesso_atender(GO, GOIANIA, id_novo, cpf_novo, TIPO_VACINA, "febre_amarela", &r);
    mostrar_resposta(&r);
    conferir(strcmp(msg_get_str(&r, "status", ""), "ATENDIDO") == 0 && msg_get_int(&r, "local", 0) == 1,
             "Novo cidadão vacinado em Goiânia como local");
    pausa();

    /* ---------------------------------------------------------------- */
    titulo("CASO 5b - Cota do mês acabou: o município continua atendendo");
    cidadao_demo goiania0;
    pegar_cidadao(GO, GOIANIA, 0, &goiania0);
    int sobra = estoque(GO, GOIANIA, TIPO_VACINA);
    narrar("Goiânia tem %d vacinas. Vamos gastar todas e pedir mais uma (cidadão %s).", sobra, goiania0.nome);
    for (int i = 0; i < sobra; i++) acesso_atender(GO, GOIANIA, goiania0.id, goiania0.cpf, TIPO_VACINA, "gripe", &r);
    conferir(estoque(GO, GOIANIA, TIPO_VACINA) == 0, "Estoque de vacinas de Goiânia chegou a 0");
    acesso_atender(GO, GOIANIA, goiania0.id, goiania0.cpf, TIPO_VACINA, "gripe", &r);
    mostrar_resposta(&r);
    conferir(strcmp(msg_get_str(&r, "status", ""), "ATENDIDO") == 0, "Atendido mesmo sem estoque (ninguém fica sem atendimento)");
    conferir(estoque(GO, GOIANIA, TIPO_VACINA) == -1, "Estoque ficou negativo: -1 (atendimento acima da cota)");
    pausa();

    /* ---------------------------------------------------------------- */
    titulo("CASO 6 - Identificação inválida");
    acesso_atender(MG, UBERLANDIA, uberlandia1.id, "111.444.777-35", TIPO_VACINA, "gripe", &r);
    mostrar_resposta(&r);
    conferir(strcmp(msg_get_str(&r, "status", ""), "RECUSADO") == 0, "CPF que não corresponde ao ID é recusado");
    uint64_t id_sp;
    id_codificar(123, 26 /* SP */, 1, &id_sp);
    char id_sp_txt[32];
    snprintf(id_sp_txt, sizeof id_sp_txt, "%" PRIu64, id_sp);
    acesso_atender(MG, UBERLANDIA, id_sp_txt, "529.982.247-25", TIPO_VACINA, "gripe", &r);
    mostrar_resposta(&r);
    conferir(strcmp(msg_get_str(&r, "status", ""), "RECUSADO") == 0, "ID de estado fora da federação simulada (SP) é recusado");
    conferir(estoque(MG, UBERLANDIA, TIPO_VACINA) == CV,
             "Pedidos recusados não consomem estoque (Uberlândia segue com %d vacinas)", CV);
    pausa();

    /* ---------------------------------------------------------------- */
    titulo("CASO 7 - Falha de um município: os dados sobrevivem (persistência)");
    int antes_v = estoque(MG, ARAGUARI, TIPO_VACINA), antes_c = estoque(MG, ARAGUARI, TIPO_CONSULTA);
    narrar("Derrubando o processo de Araguari (estoque: %d vacinas, %d consultas)...", antes_v, antes_c);
    processo_encerrar(&procs[indice_municipio(MG, ARAGUARI)]);
    conferir(estoque(MG, ARAGUARI, TIPO_VACINA) == FORA_DO_AR, "Araguari está fora do ar");
    narrar("Reiniciando Araguari SEM apagar os dados...");
    iniciar_municipio(MG, ARAGUARI, false);
    conferir(esperar_municipio(MG, ARAGUARI), "Araguari voltou ao ar");
    conferir(estoque(MG, ARAGUARI, TIPO_VACINA) == antes_v && estoque(MG, ARAGUARI, TIPO_CONSULTA) == antes_c,
             "Estoque recuperado do disco: %d vacinas, %d consultas", antes_v, antes_c);
    pausa();

    /* ---------------------------------------------------------------- */
    titulo("CASO 8 - Estado fora do ar: o município atende e guarda o aviso (store-and-forward)");
    narrar("Derrubando o processo do ESTADO de Minas Gerais...");
    processo_encerrar(&procs[1 + MG]);
    plat_dormir_ms(300);
    narrar("Cidadão de Uberlândia (%s) se vacina em Araguari com o Estado fora do ar.", uberlandia1.nome);
    acesso_atender(MG, ARAGUARI, uberlandia1.id, uberlandia1.cpf, TIPO_VACINA, "gripe", &r);
    mostrar_resposta(&r);
    conferir(strcmp(msg_get_str(&r, "status", ""), "ATENDIDO") == 0, "Atendido mesmo sem o Estado (acesso universal)");
    narrar("Religando o Estado de MG (ele recupera as pendências do disco)...");
    iniciar(1 + MG, "estado", "MG", NULL, false);
    conferir(esperar_porta(CFG.estado_rpc[MG].host, CFG.estado_rpc[MG].porta, 15000), "Estado de MG voltou ao ar");
    narrar("Aguardando o município reenviar a notificação guardada...");
    bool entregue = false;
    for (int i = 0; i < 40 && !entregue; i++) {
        msg_t e;
        msg_init(&e);
        endereco_t end = config_municipio(MG, ARAGUARI);
        if (rpc_chamar_silencioso(end.host, end.porta, "municipio.consultar_estoque", NULL, &e, 3000) == RPC_OK &&
            msg_get_int(&e, "fila", 1) == 0)
            entregue = true;
        msg_free(&e);
        if (!entregue) plat_dormir_ms(250);
    }
    conferir(entregue, "Notificação guardada foi entregue ao Estado após ele voltar");
    pausa();

    /* ---------------------------------------------------------------- */
    titulo("PASSO FINAL - Virada para o mês 4");
    narrar("Esperado: Araguari %d consultas (caso 4) e %d vacinas (caso 8); Uberlândia %d consultas e %d vacinas.",
           CC - 1, CV + 1, CC + 1, CV - 1);
    virar_mes(&ciclo);
    tabela(MG, UBERLANDIA, MG, ARAGUARI);
    conferir(strcmp(status_pendencias(&ciclo, MG), "LIMPO") == 0 && strcmp(status_pendencias(&ciclo, GO), "LIMPO") == 0,
             "Os dois estados responderam LIMPO (só houve atendimentos internos)");
    conferir(estoque(MG, ARAGUARI, TIPO_CONSULTA) == CC - 1 && estoque(MG, UBERLANDIA, TIPO_CONSULTA) == CC + 1,
             "Consultas: Araguari %d, Uberlândia %d (encaminhamento do caso 4)", CC - 1, CC + 1);
    conferir(estoque(MG, ARAGUARI, TIPO_VACINA) == CV + 1 && estoque(MG, UBERLANDIA, TIPO_VACINA) == CV - 1,
             "Vacinas: Araguari %d, Uberlândia %d (atendimento com o Estado fora do ar, caso 8)", CV + 1, CV - 1);
    conferir(estoque(GO, ITUMBIARA, TIPO_CONSULTA) == CC, "Itumbiara voltou a %d consultas (a compensação vale só um mês)", CC);
    conferir(estoque(GO, GOIANIA, TIPO_VACINA) == CV,
             "Goiânia voltou a %d vacinas (o que passou da cota não é descontado depois)", CV);
    conferir_total_nacional();
    pausa();

    /* ---------------------------------------------------------------- */
    titulo("CASO 9 - Município fora do ar na virada do mês recebe a cota quando volta");
    narrar("Derrubando Itumbiara/GO e virando para o mês 5...");
    processo_encerrar(&procs[indice_municipio(GO, ITUMBIARA)]);
    virar_mes(&ciclo);
    int mes5 = (int)msg_get_int(&ciclo, "mes", 0);
    narrar("Religando Itumbiara: o Estado de GO tenta reenviar a cota a cada 3 segundos.");
    iniciar_municipio(GO, ITUMBIARA, false);
    conferir(esperar_municipio(GO, ITUMBIARA), "Itumbiara voltou ao ar");
    bool recebeu = false;
    for (int i = 0; i < 40 && !recebeu; i++) {
        int e[N_TIPOS], mes = 0;
        if (acesso_estoque(GO, ITUMBIARA, &mes, e) == 0 && mes == mes5) recebeu = true;
        else plat_dormir_ms(250);
    }
    conferir(recebeu && estoque(GO, ITUMBIARA, TIPO_VACINA) == CV && estoque(GO, ITUMBIARA, TIPO_CONSULTA) == CC,
             "Itumbiara recebeu a cota do mês %d (%d vacinas, %d consultas) depois de voltar", mes5, CV, CC);

    msg_free(&r);
    msg_free(&ciclo);
}

int main(int argc, char **argv)
{
    plat_preparar_console();
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--pausar") == 0) opt_pausar = true;
        else if (strcmp(argv[i], "--quieto") == 0) opt_quieto = true;
        else if (strcmp(argv[i], "--manter") == 0) opt_manter = true;
        else if (strcmp(argv[i], "--subir") == 0) opt_subir = true;
        else {
            fprintf(stderr, "Opção desconhecida: %s\nUso: demo [--pausar] [--quieto] [--manter] [--subir]\n", argv[i]);
            return 2;
        }
    }
    if (plat_ir_para_raiz_do_projeto() != 0) {
        fprintf(stderr, "Rode a demo a partir da pasta do projeto (não encontrei config/rede.conf).\n");
        return 2;
    }
    config_carregar();
    net_iniciar();
    log_iniciar("DEMO", true, NULL, false);
    GO = estado_indice_por_sigla("GO");
    MG = estado_indice_por_sigla("MG");
    processo_preparar_grupo();

    titulo("SUS DISTRIBUÍDO - Distribuição e compensação de vacinas e consultas");
    printf("   Federal  <--Socket TCP-->  Estados (GO, MG)  <--RPC-->  20 Municípios  <--IPC-->  Cidadão\n");
    printf("   ID do cidadão: 64 bits = 43 (cidadão) | 5 (estado) | 16 (município)\n\n");

    narrar("Subindo 23 processos: 1 Federal, 2 Estados, 20 Municípios...");
    if (net_porta_ativa(CFG.federal.host, CFG.federal.porta)) {
        fprintf(stderr, "\nJá existe um sistema rodando na porta %d. Feche-o antes (feche a outra janela).\n",
                CFG.federal.porta);
        return 2;
    }
    iniciar(0, "federal", NULL, NULL, true);
    if (!esperar_porta(CFG.federal.host, CFG.federal.porta, 15000)) {
        fprintf(stderr, "O Federal não subiu.\n");
        encerrar_tudo();
        return 2;
    }
    for (int ie = 0; ie < N_ESTADOS; ie++) iniciar(1 + ie, "estado", ESTADOS[ie].sigla, NULL, true);
    for (int ie = 0; ie < N_ESTADOS; ie++)
        if (!esperar_porta(CFG.estado_rpc[ie].host, CFG.estado_rpc[ie].porta, 15000) ||
            !esperar_porta(CFG.estado_socket[ie].host, CFG.estado_socket[ie].porta, 15000)) {
            fprintf(stderr, "O Estado %s não subiu.\n", ESTADOS[ie].sigla);
            encerrar_tudo();
            return 2;
        }
    for (int ie = 0; ie < N_ESTADOS; ie++)
        for (int m = 1; m <= ESTADOS[ie].n_municipios; m++) iniciar_municipio(ie, m, true);
    for (int ie = 0; ie < N_ESTADOS; ie++)
        for (int m = 1; m <= ESTADOS[ie].n_municipios; m++)
            if (!esperar_municipio(ie, m)) {
                fprintf(stderr, "O município %s-%02d não subiu.\n", ESTADOS[ie].sigla, m);
                encerrar_tudo();
                return 2;
            }
    plat_dormir_ms(500);
    narrar("Todos os processos estão no ar.");

    if (opt_subir) {
        msg_t c;
        msg_init(&c);
        acesso_virar_mes(&c);
        acesso_imprimir_ciclo(&c);
        msg_free(&c);
        acesso_imprimir_estoques(NULL, NULL, 0);
        printf("\n  Sistema no ar. Em OUTRA janela use:  bin\\cidadao.exe   e   bin\\painel.exe\n");
        printf("  Pressione ENTER aqui para desligar tudo.\n");
        getchar();
        encerrar_tudo();
        return 0;
    }

    pausa();
    roteiro();

    titulo("RESUMO");
    if (falhas == 0)
        printf("   Todas as %d conferências passaram.\n", verificacoes);
    else
        printf("   %d de %d conferências falharam.\n", falhas, verificacoes);
    printf("   Logs de cada processo: pasta logs\\   |   Dados persistidos: pasta dados\\\n\n");
    fflush(stdout);

    if (opt_manter) {
        printf("  Sistema continua no ar. Em OUTRA janela use bin\\cidadao.exe e bin\\painel.exe.\n");
        printf("  Pressione ENTER para desligar tudo.\n");
        getchar();
    }
    encerrar_tudo();
    return falhas == 0 ? 0 : 1;
}
