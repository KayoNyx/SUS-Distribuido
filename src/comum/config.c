#include "config.h"

#include "msg.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

sus_config CFG;

static char *aparar(char *s)
{
    while (isspace((unsigned char)*s)) s++;
    char *fim = s + strlen(s);
    while (fim > s && isspace((unsigned char)fim[-1])) *--fim = '\0';
    return s;
}

static void ler_texto(const msg_t *m, const char *chave, char *dst, size_t n, const char *padrao)
{
    copiar(dst, n, msg_get_str(m, chave, padrao));
}

int config_carregar(void)
{
    msg_t m;
    msg_init(&m);
    int   rc = 0;
    FILE *f  = fopen("config/rede.conf", "r");
    if (f) {
        char linha[512];
        while (fgets(linha, sizeof linha, f)) {
            char *c = strchr(linha, '#');
            if (c) *c = '\0';
            char *igual = strchr(linha, '=');
            if (!igual) continue;
            *igual = '\0';
            char *k = aparar(linha), *v = aparar(igual + 1);
            if (*k) msg_set(&m, k, v);
        }
        fclose(f);
    } else {
        rc = -1;
    }

    const char *off = getenv("SUS_PORTA_OFFSET");
    CFG.offset = off ? atoi(off) : 0;

    ler_texto(&m, "federal.host", CFG.federal.host, sizeof CFG.federal.host, "127.0.0.1");
    CFG.federal.porta = (int)msg_get_int(&m, "federal.porta", 5000) + CFG.offset;
    ler_texto(&m, "escuta.host", CFG.escuta, sizeof CFG.escuta, "127.0.0.1");
    CFG.cota[TIPO_VACINA]   = (int)msg_get_int(&m, "cota.vacina", 50);
    CFG.cota[TIPO_CONSULTA] = (int)msg_get_int(&m, "cota.consulta", 50);

    for (int i = 0; i < N_ESTADOS; i++) {
        const char *uf = ESTADOS[i].sigla;
        char k[96];
        snprintf(k, sizeof k, "estado.%s.host", uf);
        ler_texto(&m, k, CFG.estado_socket[i].host, sizeof CFG.estado_socket[i].host, "127.0.0.1");
        copiar(CFG.estado_rpc[i].host, sizeof CFG.estado_rpc[i].host, CFG.estado_socket[i].host);
        snprintf(k, sizeof k, "estado.%s.porta_socket", uf);
        CFG.estado_socket[i].porta = (int)msg_get_int(&m, k, 5101 + i) + CFG.offset;
        snprintf(k, sizeof k, "estado.%s.porta_rpc", uf);
        CFG.estado_rpc[i].porta = (int)msg_get_int(&m, k, 6101 + i) + CFG.offset;
        snprintf(k, sizeof k, "municipio.%s.host", uf);
        ler_texto(&m, k, CFG.municipio_host[i], sizeof CFG.municipio_host[i], "127.0.0.1");
        snprintf(k, sizeof k, "municipio.%s.porta_base", uf);
        CFG.municipio_porta_base[i] = (int)msg_get_int(&m, k, 7100 + 100 * i) + CFG.offset;
    }
    msg_free(&m);
    return rc;
}

endereco_t config_municipio(int indice_estado, int codigo)
{
    endereco_t e;
    copiar(e.host, sizeof e.host, CFG.municipio_host[indice_estado]);
    e.porta = CFG.municipio_porta_base[indice_estado] + codigo;
    return e;
}

void config_nome_pipe(int indice_estado, int codigo, char *buf, size_t n)
{
    snprintf(buf, n, "sus_%d_%s_%02d", CFG.offset, ESTADOS[indice_estado].sigla, codigo);
}
