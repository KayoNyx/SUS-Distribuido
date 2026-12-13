#include "grafo.h"

void grafo_dijkstra(const estado_info *e, int origem, int dist[], int anterior[])
{
    int  n = e->n_municipios;
    bool visitado[MAX_MUNICIPIOS + 1] = { false };
    for (int v = 0; v <= n; v++) {
        dist[v]     = GRAFO_INFINITO;
        anterior[v] = 0;
    }
    if (origem < 1 || origem > n) return;
    dist[origem] = 0;

    for (int passo = 0; passo < n; passo++) {
        /* escolhe o vértice não visitado mais próximo */
        int u = 0;
        for (int v = 1; v <= n; v++)
            if (!visitado[v] && (u == 0 || dist[v] < dist[u])) u = v;
        if (u == 0 || dist[u] == GRAFO_INFINITO) break;
        visitado[u] = true;

        /* relaxa as estradas que saem de u (o grafo é não direcionado) */
        for (int i = 0; i < e->n_estradas; i++) {
            const estrada_info *s = &e->estradas[i];
            int vizinho = 0;
            if (s->a == u)
                vizinho = s->b;
            else if (s->b == u)
                vizinho = s->a;
            if (vizinho < 1 || vizinho > n || visitado[vizinho]) continue;
            if (dist[u] + s->km < dist[vizinho]) {
                dist[vizinho]     = dist[u] + s->km;
                anterior[vizinho] = u;
            }
        }
    }
}

int grafo_rota(const int anterior[], int origem, int destino, int rota[], int max)
{
    int inverso[MAX_MUNICIPIOS + 1];
    int n = 0;
    for (int v = destino; v != 0 && n <= MAX_MUNICIPIOS; v = anterior[v]) {
        inverso[n++] = v;
        if (v == origem) break;
    }
    if (n == 0 || inverso[n - 1] != origem) return 0; /* sem caminho */
    int k = 0;
    for (int i = n - 1; i >= 0 && k < max; i--) rota[k++] = inverso[i];
    return k;
}
