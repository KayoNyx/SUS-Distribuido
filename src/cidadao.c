/*
 * cidadao.c - Programa do cidadão: pede atendimento a um município por IPC.
 *
 * Uso direto:
 *   cidadao <UF> <municipio> <ID> <CPF> <vacina|consulta> <servico>
 *   ex.: cidadao MG 2 12779522 123.456.789-09 vacina gripe
 *
 * Sem argumentos, abre um menu interativo.
 */
#include "comum/acesso.h"
#include "comum/ids.h"
#include "comum/ipc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void ler_linha(const char *pergunta, char *buf, size_t n)
{
    printf("%s", pergunta);
    fflush(stdout);
    if (!fgets(buf, (int)n, stdin)) {
        buf[0] = '\0';
        return;
    }
    buf[strcspn(buf, "\r\n")] = '\0';
}

static void mostrar(const msg_t *r)
{
    printf("\n  %s  %s\n", msg_get_str(r, "status", "?"), msg_get_str(r, "mensagem", ""));
    printf("  Estoque do município (mês %lld): %lld vacinas, %lld consultas\n\n", msg_get_int(r, "mes", 0),
           msg_get_int(r, "vacina", 0), msg_get_int(r, "consulta", 0));
}

/* Valida os dados digitados e manda o pedido ao município. Devolve 0 se deu certo. */
static int pedir_atendimento(const char *uf, int mun, const char *id, const char *cpf, const char *tipo_txt,
                             const char *servico)
{
    int ie   = estado_indice_por_sigla(uf);
    int tipo = tipo_de_texto(tipo_txt);
    if (ie < 0 || !municipio_info_de(ie, mun)) {
        fprintf(stderr, "Município inválido: %s %d\n", uf, mun);
        return 1;
    }
    if (tipo < 0) {
        fprintf(stderr, "Tipo deve ser 'vacina' ou 'consulta'\n");
        return 1;
    }
    char nome[80];
    nome_municipio(ie, mun, nome, sizeof nome);
    printf("  Conectando ao município %s por IPC (%s)...\n", nome, ipc_mecanismo());
    msg_t r;
    msg_init(&r);
    if (acesso_atender(ie, mun, id, cpf, tipo, servico, &r) != 0) {
        fprintf(stderr, "  Não foi possível falar com o município (o sistema está no ar?)\n");
        msg_free(&r);
        return 1;
    }
    mostrar(&r);
    msg_free(&r);
    return 0;
}

static void listar_servicos(int tipo)
{
    printf("  Serviços de %s:", tipo_nome(tipo));
    for (int i = 0; i < N_SERVICOS; i++) printf(" %s", servico_nome(tipo, i));
    printf("\n");
}

static int interativo(void)
{
    printf("\n  === Atendimento ao cidadão (SUS Distribuído) ===\n\n");
    for (int ie = 0; ie < N_ESTADOS; ie++) {
        printf("  %s:", ESTADOS[ie].sigla);
        for (int m = 0; m < ESTADOS[ie].n_municipios; m++)
            printf(" %d=%s", ESTADOS[ie].municipios[m].codigo, ESTADOS[ie].municipios[m].nome);
        printf("\n");
    }
    printf("  (Use 'bin\\painel.exe cidadaos MG 2' para ver IDs e CPFs cadastrados)\n\n");

    char uf[8], mun[8], id[32], cpf[32], tipo[16], servico[32];
    for (;;) {
        ler_linha("  Estado (GO/MG, vazio para sair): ", uf, sizeof uf);
        if (uf[0] == '\0') return 0;
        ler_linha("  Código do município: ", mun, sizeof mun);
        ler_linha("  ID do cidadão (64 bits): ", id, sizeof id);
        ler_linha("  CPF: ", cpf, sizeof cpf);
        ler_linha("  vacina ou consulta? ", tipo, sizeof tipo);
        int t = tipo_de_texto(tipo);
        if (t >= 0) listar_servicos(t);
        ler_linha("  Serviço: ", servico, sizeof servico);
        pedir_atendimento(uf, atoi(mun), id, cpf, tipo, servico);
    }
}

int main(int argc, char **argv)
{
    plat_preparar_console();
    plat_ir_para_raiz_do_projeto();
    config_carregar();
    net_iniciar();

    if (argc == 1) return interativo(); /* sem argumentos: menu */

    if (argc != 7) {
        fprintf(stderr, "Uso: cidadao <UF> <municipio> <ID> <CPF> <vacina|consulta> <servico>\n"
                        "     cidadao            (menu interativo)\n");
        return 1;
    }
    const char *uf        = argv[1];
    int         municipio = atoi(argv[2]);
    const char *id        = argv[3];
    const char *cpf       = argv[4];
    const char *tipo      = argv[5];
    const char *servico   = argv[6];
    return pedir_atendimento(uf, municipio, id, cpf, tipo, servico);
}
