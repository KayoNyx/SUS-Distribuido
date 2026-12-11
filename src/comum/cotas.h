/*
 * cotas.h - Regra de compensação de cotas (função pura, sem rede).
 *
 * Cota do município no mês seguinte:
 *
 *     cota = base  - dívida anterior  + soma dos ajustes do município
 *
 * Ajustes:  -1 para o município de ORIGEM do cidadão atendido fora
 *           +1 para o município que PRESTOU o atendimento
 *
 * Se o resultado ficar negativo, o município recebe 0 e o que faltou vira
 * "dívida", descontada nos meses seguintes. Assim a soma de cotas + dívidas
 * do país se mantém constante (nada é criado nem perdido).
 */
#ifndef SUS_COTAS_H
#define SUS_COTAS_H

#include "dados.h"

typedef struct {
    int municipio; /* código do município (1..n) */
    int tipo;      /* TIPO_VACINA ou TIPO_CONSULTA */
    int delta;     /* -1 ou +1 (ou outro valor) */
} cota_ajuste;

typedef struct {
    int cota[N_TIPOS];   /* saída: cota do mês */
    int divida[N_TIPOS]; /* entrada: dívida anterior / saída: dívida nova */
} cota_municipio;

/* mun[1..n]. Ajustes com município fora de 1..n ou tipo inválido são ignorados. */
void cotas_calcular(int n, const int base[N_TIPOS], const cota_ajuste *ajustes, int n_ajustes,
                    cota_municipio mun[]);

#endif
