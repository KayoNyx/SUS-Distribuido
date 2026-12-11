/*
 * ids.h - Identificador do cidadão de 64 bits e CPF.
 *
 * Layout do ID (padrão ID > E > M, do bit mais significativo para o menos):
 *
 *   63                         21 20      16 15              0
 *   +-----------------------------+----------+----------------+
 *   |   ID do cidadão (43 bits)   | UF (5 b) | Município (16) |
 *   +-----------------------------+----------+----------------+
 *
 * - 43 bits: até 8,7 trilhões de cidadãos por (estado, município)
 * - 5 bits : até 32 estados (o Brasil tem 26 estados + DF = 27)
 * - 16 bits: até 65.536 municípios (o Brasil tem ~5.570)
 *
 * Observação: o código do município é numerado DENTRO de cada estado
 * (GO-01, GO-02, ... / MG-01, MG-02, ...). Por isso "ser do município" exige
 * comparar estado E município juntos. O código do IBGE (7 dígitos) não cabe
 * em 16 bits e por isso não é usado.
 */
#ifndef SUS_IDS_H
#define SUS_IDS_H

#include "plataforma.h"

#define ID_BITS_CIDADAO   43
#define ID_BITS_ESTADO    5
#define ID_BITS_MUNICIPIO 16

#define ID_DESLOC_MUNICIPIO 0
#define ID_DESLOC_ESTADO    ID_BITS_MUNICIPIO                    /* 16 */
#define ID_DESLOC_CIDADAO   (ID_BITS_MUNICIPIO + ID_BITS_ESTADO) /* 21 */

#define ID_MASCARA_MUNICIPIO ((1ull << ID_BITS_MUNICIPIO) - 1) /* 0xFFFF */
#define ID_MASCARA_ESTADO    ((1ull << ID_BITS_ESTADO) - 1)    /* 0x1F */
#define ID_MASCARA_CIDADAO   ((1ull << ID_BITS_CIDADAO) - 1)

typedef struct {
    uint64_t cidadao;   /* 43 bits */
    unsigned estado;    /*  5 bits */
    unsigned municipio; /* 16 bits */
} id_partes;

/* Monta o ID. Retorna 0 se ok, -1 se algum campo não couber nos bits. */
int       id_codificar(uint64_t cidadao, unsigned estado, unsigned municipio, uint64_t *saida);
id_partes id_decodificar(uint64_t id);
/* "17>11>2"  (cidadão > estado > município) */
void      id_formatar(uint64_t id, char *buf, size_t n);
/* Converte texto decimal em ID; -1 se inválido. */
int       id_de_texto(const char *texto, uint64_t *saida);

/* ---- CPF ---- */
int  cpf_normalizar(const char *entrada, char saida[12]); /* só os 11 dígitos; -1 se inválido */
bool cpf_valido(const char *entrada);                     /* confere os dígitos verificadores */
void cpf_gerar(uint64_t semente, char saida[12]);          /* gera CPF fictício válido */
void cpf_formatar(const char *cpf11, char saida[15]);      /* 000.000.000-00 */

#endif
