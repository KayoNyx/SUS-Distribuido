#include "acesso.h"

#include "ipc.h"
#include "rpc.h"

#include <stdio.h>
#include <string.h>

static int pedido_ipc(int ie, int mun, const msg_t *q, msg_t *res)
{
    char pipe[64];
    config_nome_pipe(ie, mun, pipe, sizeof pipe);
    msg_limpar(res);
    ipc_conexao *c = ipc_conectar(pipe, 5000);
    if (!c) return -1;
    int rc = (ipc_enviar(c, q) == 0 && ipc_receber(c, res) == 0) ? 0 : -1;
    ipc_fechar(c);
    return rc;
}

int acesso_atender(int ie, int mun, const char *id, const char *cpf, int tipo, const char *servico, msg_t *res)
{
    msg_t q;
    msg_init(&q);
    msg_set(&q, "tipo", "ATENDER");
    msg_set(&q, "id", id);
    msg_set(&q, "cpf", cpf);
    msg_set(&q, "tipo_atendimento", tipo_nome(tipo));
    msg_set(&q, "servico", servico);
    int rc = pedido_ipc(ie, mun, &q, res);
    msg_free(&q);
    return rc;
}

int acesso_historico(int ie, int mun, msg_t *res)
{
    msg_t q;
    msg_init(&q);
    msg_set(&q, "tipo", "HISTORICO");
    int rc = pedido_ipc(ie, mun, &q, res);
    msg_free(&q);
    return rc;
}

static int pedido_federal(const char *tipo, msg_t *res, int timeout_ms)
{
    msg_t q;
    msg_init(&q);
    msg_set(&q, "tipo", tipo);
    msg_limpar(res);
    int    rc = -1;
    sock_t s  = net_conectar(CFG.federal.host, CFG.federal.porta, 2000);
    if (s != SOCK_INVALIDO) {
        net_timeout(s, timeout_ms);
        rc = (msg_enviar(s, &q) == 0 && msg_receber(s, res) == 0) ? 0 : -1;
        net_fechar(s);
    }
    msg_free(&q);
    return rc;
}

int acesso_virar_mes(msg_t *res) { return pedido_federal("ADMIN_VIRAR_MES", res, 120000); }
int acesso_status_federal(msg_t *res) { return pedido_federal("ADMIN_STATUS", res, 10000); }

int acesso_estoque(int ie, int mun, int *mes, int estoque[N_TIPOS])
{
    return stub_municipio_consultar_estoque(ie, mun, true, mes, estoque) == RPC_OK ? 0 : -1;
}

int acesso_listar_cidadaos(int ie, int mun, msg_t *res)
{
    msg_t a;
    msg_init(&a);
    msg_set_int(&a, "municipio", mun);
    int rc = rpc_chamar_silencioso(CFG.estado_rpc[ie].host, CFG.estado_rpc[ie].porta, "estado.listar_cidadaos",
                                   &a, res, TIMEOUT_PADRAO_MS);
    msg_free(&a);
    return rc == RPC_OK ? 0 : -1;
}

int acesso_cadastrar(int ie, int mun, const char *nome, const char *cpf, msg_t *res)
{
    msg_t a;
    msg_init(&a);
    msg_set_int(&a, "municipio", mun);
    msg_set(&a, "nome", nome);
    msg_set(&a, "cpf", cpf);
    int rc = rpc_chamar_silencioso(CFG.estado_rpc[ie].host, CFG.estado_rpc[ie].porta, "estado.cadastrar_cidadao",
                                   &a, res, TIMEOUT_PADRAO_MS);
    msg_free(&a);
    return rc;
}

/* Preenche com espaços até 'largura' caracteres visíveis (UTF-8). */
static void imprimir_coluna(const char *texto, int largura)
{
    int vis = 0;
    for (const char *p = texto; *p; p++)
        if (((unsigned char)*p & 0xC0) != 0x80) vis++;
    fputs(texto, stdout);
    for (int i = vis; i < largura; i++) putchar(' ');
}

/* Linha de traços da tabela, com um "+" entre as colunas dos estados. */
static void imprimir_linha(void)
{
    for (int ie = 0; ie < N_ESTADOS; ie++) {
        printf("-----------------------------------------------");
        if (ie + 1 < N_ESTADOS) printf("--+--");
    }
    printf("\n");
}

void acesso_imprimir_estoques(const int destaque_ie[], const int destaque_mun[], int n_destaques)
{
    int max_mun = 0, mes = 0;
    for (int ie = 0; ie < N_ESTADOS; ie++)
        if (ESTADOS[ie].n_municipios > max_mun) max_mun = ESTADOS[ie].n_municipios;

    int  est[MAX_ESTADOS][MAX_MUNICIPIOS + 1][N_TIPOS];
    bool fora_do_ar[MAX_ESTADOS][MAX_MUNICIPIOS + 1];
    int  total[MAX_ESTADOS][N_TIPOS] = { { 0 } };
    for (int ie = 0; ie < N_ESTADOS; ie++)
        for (int m = 1; m <= ESTADOS[ie].n_municipios; m++) {
            int mm = 0;
            fora_do_ar[ie][m] = acesso_estoque(ie, m, &mm, est[ie][m]) != 0;
            if (!fora_do_ar[ie][m]) {
                if (mm > mes) mes = mm;
                for (int t = 0; t < N_TIPOS; t++) total[ie][t] += est[ie][m][t];
            }
        }

    /* cada coluna de estado: nome (28) + vacinas (8) + consultas (11) = 47 caracteres */
    printf("\n   Estoque atual - mês %d\n   ", mes);
    for (int ie = 0; ie < N_ESTADOS; ie++) {
        char rot[64];
        snprintf(rot, sizeof rot, "%s (%s)", ESTADOS[ie].nome, ESTADOS[ie].sigla);
        imprimir_coluna(rot, 28);
        printf("%8s%11s", "vacinas", "consultas");
        if (ie + 1 < N_ESTADOS) printf("  |  ");
    }
    printf("\n   ");
    imprimir_linha();
    for (int m = 1; m <= max_mun; m++) {
        printf("   ");
        for (int ie = 0; ie < N_ESTADOS; ie++) {
            char nome[80];
            nome_municipio(ie, m, nome, sizeof nome);
            /* os municípios citados no passo da demo ganham um "*" na frente */
            bool destaque = false;
            for (int d = 0; d < n_destaques; d++)
                if (destaque_ie[d] == ie && destaque_mun[d] == m) destaque = true;
            if (destaque) printf("* ");
            else printf("  ");
            imprimir_coluna(nome, 26);
            if (fora_do_ar[ie][m]) printf("%19s", "(fora do ar)");
            else printf("%8d%11d", est[ie][m][0], est[ie][m][1]);
            if (ie + 1 < N_ESTADOS) printf("  |  ");
        }
        printf("\n");
    }
    printf("   ");
    imprimir_linha();
    printf("   ");
    for (int ie = 0; ie < N_ESTADOS; ie++) {
        char rot[64];
        snprintf(rot, sizeof rot, "TOTAL %s", ESTADOS[ie].sigla);
        imprimir_coluna(rot, 28);
        printf("%8d%11d", total[ie][0], total[ie][1]);
        if (ie + 1 < N_ESTADOS) printf("  |  ");
    }
    printf("\n\n");
    fflush(stdout);
}

void acesso_imprimir_ciclo(const msg_t *res)
{
    printf("\n   Resultado do ciclo mensal -> mês %lld\n", msg_get_int(res, "mes", 0));
    int n = (int)msg_get_int(res, "n", 0);
    for (int i = 0; i < n; i++) {
        const char *situacao = "NÃO ENTREGUE";
        if (msg_get_item_int(res, "e", i, "distribuido", 0) == 1) situacao = "entregue";
        printf("     %-3s pendências: %-15s (%lld)   lote: %lld vacinas, %lld consultas   %s\n",
               msg_get_item(res, "e", i, "uf", "?"), msg_get_item(res, "e", i, "pendencias_status", "?"),
               msg_get_item_int(res, "e", i, "pendencias_n", 0), msg_get_item_int(res, "e", i, "vacina_total", 0),
               msg_get_item_int(res, "e", i, "consulta_total", 0), situacao);
    }
    fflush(stdout);
}
