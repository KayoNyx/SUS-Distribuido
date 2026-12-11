/*
 * config.h - Endereços de rede e cotas, lidos de config/rede.conf.
 *
 * Para rodar em máquinas diferentes basta trocar os "host" do arquivo.
 * A variável de ambiente SUS_PORTA_OFFSET soma um valor a todas as portas
 * (os testes automáticos usam isso para não conflitar com a demonstração).
 */
#ifndef SUS_CONFIG_H
#define SUS_CONFIG_H

#include "dados.h"

typedef struct {
    char host[64];
    int  porta;
} endereco_t;

typedef struct {
    endereco_t federal;
    char       escuta[64]; /* endereço onde os servidores escutam (127.0.0.1 ou 0.0.0.0) */
    int        cota[N_TIPOS];
    int        offset;
    endereco_t estado_socket[MAX_ESTADOS];
    endereco_t estado_rpc[MAX_ESTADOS];
    char       municipio_host[MAX_ESTADOS][64];
    int        municipio_porta_base[MAX_ESTADOS];
} sus_config;

extern sus_config CFG;

int        config_carregar(void); /* 0 ok; -1 se o arquivo não existir (usa padrões) */
endereco_t config_municipio(int indice_estado, int codigo);
void       config_nome_pipe(int indice_estado, int codigo, char *buf, size_t n);

#endif
