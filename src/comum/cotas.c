#include "cotas.h"

void cotas_calcular(int n, const int base[N_TIPOS], const cota_ajuste *ajustes, int n_ajustes,
                    cota_municipio mun[])
{
    int valor[MAX_MUNICIPIOS + 1][N_TIPOS];

    for (int m = 1; m <= n; m++)
        for (int t = 0; t < N_TIPOS; t++) valor[m][t] = base[t] - mun[m].divida[t];

    for (int i = 0; i < n_ajustes; i++) {
        const cota_ajuste *a = &ajustes[i];
        if (a->municipio < 1 || a->municipio > n || a->tipo < 0 || a->tipo >= N_TIPOS) continue;
        valor[a->municipio][a->tipo] += a->delta;
    }

    for (int m = 1; m <= n; m++)
        for (int t = 0; t < N_TIPOS; t++) {
            if (valor[m][t] < 0) {
                mun[m].cota[t]   = 0;
                mun[m].divida[t] = -valor[m][t];
            } else {
                mun[m].cota[t]   = valor[m][t];
                mun[m].divida[t] = 0;
            }
        }
}
