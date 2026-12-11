/*
 * painel.c - Painel administrativo (linha de comando).
 *
 *   painel estoques                       tabela de estoque de todos os municípios
 *   painel virar-mes                      pede ao Federal o ciclo mensal
 *   painel status                         situação do Federal e dos estados
 *   painel cidadaos <UF> <municipio>      lista IDs/CPFs cadastrados
 *   painel cadastrar <UF> <municipio> "<nome>" <CPF>
 *   painel historico <UF> <municipio>     avisos e atendimentos do município
 *   painel decodificar <ID>               mostra os campos do ID de 64 bits
 */
#include "comum/acesso.h"
#include "comum/ids.h"
#include "comum/rpc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void uso(void)
{
    fprintf(stderr,
            "Uso:\n"
            "  painel estoques\n"
            "  painel virar-mes\n"
            "  painel status\n"
            "  painel cidadaos <UF> <municipio>\n"
            "  painel cadastrar <UF> <municipio> \"<nome>\" <CPF>\n"
            "  painel historico <UF> <municipio>\n"
            "  painel decodificar <ID>\n");
}

static int municipio_arg(char **argv, int *ie, int *mun)
{
    *ie  = estado_indice_por_sigla(argv[0]);
    *mun = atoi(argv[1]);
    if (*ie < 0 || !municipio_info_de(*ie, *mun)) {
        fprintf(stderr, "Município inválido: %s %s\n", argv[0], argv[1]);
        return -1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    plat_preparar_console();
    plat_ir_para_raiz_do_projeto();
    config_carregar();
    net_iniciar();
    if (argc < 2) { uso(); return 1; }
    const char *cmd = argv[1];
    msg_t r;
    msg_init(&r);
    int rc = 0, ie, mun;

    if (strcmp(cmd, "estoques") == 0) {
        acesso_imprimir_estoques(NULL, NULL, 0);
    } else if (strcmp(cmd, "virar-mes") == 0) {
        if (acesso_virar_mes(&r) == 0) acesso_imprimir_ciclo(&r);
        else { fprintf(stderr, "Federal indisponível\n"); rc = 1; }
    } else if (strcmp(cmd, "status") == 0) {
        if (acesso_status_federal(&r) == 0) {
            printf("  Federal: mês %lld | ajustes aguardando o próximo lote: %lld | eventos processados: %lld\n",
                   msg_get_int(&r, "mes", 0), msg_get_int(&r, "ajustes_pendentes", 0),
                   msg_get_int(&r, "eventos_processados", 0));
            for (int i = 0; i < N_ESTADOS; i++) {
                msg_t s;
                msg_init(&s);
                if (rpc_chamar_silencioso(CFG.estado_rpc[i].host, CFG.estado_rpc[i].porta, "estado.status", NULL, &s,
                                          5000) == RPC_OK)
                    printf("  %s: mês %lld | %lld cidadãos | pendências internas: %lld | interestaduais: %lld\n",
                           ESTADOS[i].sigla, msg_get_int(&s, "mes", 0), msg_get_int(&s, "cidadaos", 0),
                           msg_get_int(&s, "pendencias_internas", 0), msg_get_int(&s, "pendencias_interestaduais", 0));
                else
                    printf("  %s: fora do ar\n", ESTADOS[i].sigla);
                msg_free(&s);
            }
        } else { fprintf(stderr, "Federal indisponível\n"); rc = 1; }
    } else if (strcmp(cmd, "cidadaos") == 0 && argc >= 4) {
        if (municipio_arg(argv + 2, &ie, &mun) != 0) return 1;
        if (acesso_listar_cidadaos(ie, mun, &r) == 0) {
            int n = (int)msg_get_int(&r, "n", 0);
            printf("  %-22s %-12s %-16s %s\n", "ID (64 bits)", "ID>E>M", "CPF", "Nome");
            for (int i = 0; i < n; i++) {
                uint64_t id = 0;
                id_de_texto(msg_get_item(&r, "c", i, "id", "0"), &id);
                char idf[48], cpf[16];
                id_formatar(id, idf, sizeof idf);
                cpf_formatar(msg_get_item(&r, "c", i, "cpf", "00000000000"), cpf);
                printf("  %-22" PRIu64 " %-12s %-16s %s\n", id, idf, cpf, msg_get_item(&r, "c", i, "nome", ""));
            }
        } else { fprintf(stderr, "Estado indisponível\n"); rc = 1; }
    } else if (strcmp(cmd, "cadastrar") == 0 && argc >= 6) {
        if (municipio_arg(argv + 2, &ie, &mun) != 0) return 1;
        if (acesso_cadastrar(ie, mun, argv[4], argv[5], &r) == 0)
            printf("  Cadastrado. ID = %s  (%s)\n", msg_get_str(&r, "id", "?"), msg_get_str(&r, "id_formatado", ""));
        else { fprintf(stderr, "  Cadastro recusado: %s\n", msg_get_str(&r, "rpc.erro", "estado indisponível")); rc = 1; }
    } else if (strcmp(cmd, "historico") == 0 && argc >= 4) {
        if (municipio_arg(argv + 2, &ie, &mun) != 0) return 1;
        if (acesso_historico(ie, mun, &r) == 0) {
            int n = (int)msg_get_int(&r, "n", 0);
            for (int i = 0; i < n; i++) printf("  - %s\n", msg_get_item(&r, "h", i, "texto", ""));
            if (n == 0) printf("  (vazio)\n");
        } else { fprintf(stderr, "Município indisponível\n"); rc = 1; }
    } else if (strcmp(cmd, "decodificar") == 0 && argc >= 3) {
        uint64_t id;
        if (id_de_texto(argv[2], &id) != 0) { fprintf(stderr, "ID inválido\n"); return 1; }
        id_partes p = id_decodificar(id);
        printf("  ID %" PRIu64 " = 0x%016" PRIX64 "\n", id, id);
        printf("    cidadão   (43 bits, id >> 21)          = %" PRIu64 "\n", p.cidadao);
        printf("    estado    (5 bits, (id >> 16) & 0x1F)  = %u (%s)\n", p.estado, uf_sigla(p.estado));
        printf("    município (16 bits, id & 0xFFFF)       = %u\n", p.municipio);
    } else {
        uso();
        rc = 1;
    }
    msg_free(&r);
    return rc;
}
