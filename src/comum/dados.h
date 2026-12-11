/*
 * dados.h - Catálogo fixo da simulação: estados, municípios, serviços que
 * cada município oferece e a malha de estradas usada para indicar o
 * município mais próximo (grafo).
 */
#ifndef SUS_DADOS_H
#define SUS_DADOS_H

#include "plataforma.h"

#define MAX_ESTADOS    2
#define MAX_MUNICIPIOS 10

enum { TIPO_VACINA = 0, TIPO_CONSULTA = 1, N_TIPOS = 2 };

/* Vacinas (bits) */
#define V_GRIPE          (1u << 0)
#define V_COVID19        (1u << 1)
#define V_FEBRE_AMARELA  (1u << 2)
#define V_HEPATITE_B     (1u << 3)
#define V_TRIPLICE_VIRAL (1u << 4)
#define V_BASICAS        (V_GRIPE | V_COVID19 | V_TRIPLICE_VIRAL)
#define V_TODAS          (0x1Fu)

/* Especialidades de consulta (bits) */
#define E_CLINICO_GERAL (1u << 0)
#define E_PEDIATRIA     (1u << 1)
#define E_CARDIOLOGIA   (1u << 2)
#define E_ORTOPEDIA     (1u << 3)
#define E_DERMATOLOGIA  (1u << 4)
#define E_BASICAS       (E_CLINICO_GERAL | E_PEDIATRIA)
#define E_TODAS         (0x1Fu)

#define N_SERVICOS 5

typedef struct {
    int         codigo; /* 1..n, numerado dentro do estado */
    const char *nome;
    unsigned    vacinas;
    unsigned    especialidades;
} municipio_info;

typedef struct {
    int a, b; /* códigos dos municípios */
    int km;   /* distância aproximada por rodovia (para simulação) */
} estrada_info;

typedef struct {
    int                   codigo; /* 5 bits do ID */
    const char           *sigla;
    const char           *nome;
    int                   n_municipios;
    const municipio_info *municipios;
    int                   n_estradas;
    const estrada_info   *estradas;
} estado_info;

extern const int         N_ESTADOS;
extern const estado_info ESTADOS[MAX_ESTADOS];

const char           *tipo_nome(int tipo);            /* "VACINA" / "CONSULTA" */
int                   tipo_de_texto(const char *txt); /* -1 se inválido */
const char           *servico_nome(int tipo, int indice);
unsigned              servico_bit(int tipo, const char *nome); /* 0 se não existe */
bool                  municipio_oferece(const municipio_info *m, int tipo, const char *servico);

const char           *uf_sigla(unsigned codigo); /* tabela das 27 UFs */
int                   estado_indice_por_codigo(unsigned codigo); /* -1 se não participa */
int                   estado_indice_por_sigla(const char *sigla);
const municipio_info *municipio_info_de(int indice_estado, int codigo);

#endif
