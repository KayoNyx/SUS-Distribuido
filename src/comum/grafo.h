/*
 * grafo.h - Rotas entre municípios de um estado (algoritmo de Dijkstra).
 *
 * Os municípios são vértices e as estradas são arestas com peso em km.
 * Quando um município não oferece um serviço (ou está sem estoque), o
 * Estado usa estas funções para indicar o município mais próximo que
 * tenha o serviço disponível.
 */
#ifndef SUS_GRAFO_H
#define SUS_GRAFO_H

#include "dados.h"

#define GRAFO_INFINITO 0x3FFFFFFF

/* Preenche dist[1..n] (km) e anterior[1..n] a partir de 'origem'. */
void grafo_dijkstra(const estado_info *e, int origem, int dist[], int anterior[]);

/* Monta a rota origem -> destino em rota[]; devolve a quantidade de vértices. */
int  grafo_rota(const int anterior[], int origem, int destino, int rota[], int max);

#endif
