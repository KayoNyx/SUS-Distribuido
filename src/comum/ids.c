#include "ids.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int id_codificar(uint64_t cidadao, unsigned estado, unsigned municipio, uint64_t *saida)
{
    if (cidadao > ID_MASCARA_CIDADAO || estado > ID_MASCARA_ESTADO || municipio > ID_MASCARA_MUNICIPIO)
        return -1;
    *saida = (cidadao << ID_DESLOC_CIDADAO)
           | ((uint64_t)estado << ID_DESLOC_ESTADO)
           | ((uint64_t)municipio << ID_DESLOC_MUNICIPIO);
    return 0;
}

id_partes id_decodificar(uint64_t id)
{
    id_partes p;
    p.cidadao   = (id >> ID_DESLOC_CIDADAO) & ID_MASCARA_CIDADAO;
    p.estado    = (unsigned)((id >> ID_DESLOC_ESTADO) & ID_MASCARA_ESTADO);
    p.municipio = (unsigned)((id >> ID_DESLOC_MUNICIPIO) & ID_MASCARA_MUNICIPIO);
    return p;
}

void id_formatar(uint64_t id, char *buf, size_t n)
{
    id_partes p = id_decodificar(id);
    snprintf(buf, n, "%" PRIu64 ">%u>%u", p.cidadao, p.estado, p.municipio);
}

int id_de_texto(const char *texto, uint64_t *saida)
{
    if (!texto) return -1;
    while (isspace((unsigned char)*texto)) texto++;
    if (!isdigit((unsigned char)*texto)) return -1;
    errno = 0;
    char *fim;
    unsigned long long v = strtoull(texto, &fim, 10);
    while (isspace((unsigned char)*fim)) fim++;
    if (errno != 0 || *fim != '\0') return -1;
    *saida = (uint64_t)v;
    return 0;
}

/* ------------------------------------------------------------------ CPF */

int cpf_normalizar(const char *entrada, char saida[12])
{
    int n = 0;
    if (!entrada) return -1;
    for (const char *p = entrada; *p; p++) {
        if (isdigit((unsigned char)*p)) {
            if (n == 11) return -1;
            saida[n++] = *p;
        } else if (*p != '.' && *p != '-' && *p != ' ') {
            return -1;
        }
    }
    saida[n] = '\0';
    return n == 11 ? 0 : -1;
}

static int digito_verificador(const char *d, int qtd)
{
    int soma = 0;
    for (int i = 0; i < qtd; i++) soma += (d[i] - '0') * (qtd + 1 - i);
    int r = (soma * 10) % 11;
    return r == 10 ? 0 : r;
}

bool cpf_valido(const char *entrada)
{
    char c[12];
    if (cpf_normalizar(entrada, c) != 0) return false;
    bool todos_iguais = true;
    for (int i = 1; i < 11; i++)
        if (c[i] != c[0]) todos_iguais = false;
    if (todos_iguais) return false;
    return digito_verificador(c, 9) == c[9] - '0' && digito_verificador(c, 10) == c[10] - '0';
}

/* Gera um CPF fictício válido. A mesma semente sempre gera o mesmo CPF,
 * por isso o cadastro inicial sai igual em toda execução. */
void cpf_gerar(unsigned semente, char saida[12])
{
    srand(semente);
    do {
        for (int i = 0; i < 9; i++) saida[i] = (char)('0' + rand() % 10);
        saida[9]  = (char)('0' + digito_verificador(saida, 9));
        saida[10] = (char)('0' + digito_verificador(saida, 10));
        saida[11] = '\0';
    } while (!cpf_valido(saida)); /* evita os casos como 000.000.000-00 */
}

void cpf_formatar(const char *cpf11, char saida[15])
{
    if (strlen(cpf11) != 11) { /* não é um CPF só com dígitos: mostra como veio */
        copiar(saida, 15, cpf11);
        return;
    }
    snprintf(saida, 15, "%.3s.%.3s.%.3s-%.2s", cpf11, cpf11 + 3, cpf11 + 6, cpf11 + 9);
}
