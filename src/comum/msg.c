#include "msg.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void msg_init(msg_t *m)
{
    m->campos = NULL;
    m->n      = 0;
    m->cap    = 0;
}

void msg_limpar(msg_t *m)
{
    for (int i = 0; i < m->n; i++) {
        free(m->campos[i].chave);
        free(m->campos[i].valor);
    }
    m->n = 0;
}

void msg_free(msg_t *m)
{
    msg_limpar(m);
    free(m->campos);
    m->campos = NULL;
    m->cap    = 0;
}

static int achar(const msg_t *m, const char *chave)
{
    for (int i = 0; i < m->n; i++)
        if (strcmp(m->campos[i].chave, chave) == 0) return i;
    return -1;
}

void msg_set(msg_t *m, const char *chave, const char *valor)
{
    if (!valor) valor = "";
    int i = achar(m, chave);
    if (i >= 0) {
        char *novo = xstrdup(valor);
        free(m->campos[i].valor);
        m->campos[i].valor = novo;
        return;
    }
    m->campos = garantir_espaco(m->campos, m->n, &m->cap, sizeof *m->campos);
    m->campos[m->n].chave = xstrdup(chave);
    m->campos[m->n].valor = xstrdup(valor);
    m->n++;
}

void msg_copiar(msg_t *destino, const msg_t *origem)
{
    for (int i = 0; i < origem->n; i++) msg_set(destino, origem->campos[i].chave, origem->campos[i].valor);
}

void msg_setf(msg_t *m, const char *chave, const char *fmt, ...)
{
    char buf[4096];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    msg_set(m, chave, buf);
}

void msg_set_int(msg_t *m, const char *chave, long long v) { msg_setf(m, chave, "%lld", v); }
void msg_set_u64(msg_t *m, const char *chave, uint64_t v) { msg_setf(m, chave, "%" PRIu64, v); }

const char *msg_get(const msg_t *m, const char *chave)
{
    int i = achar(m, chave);
    return i < 0 ? NULL : m->campos[i].valor;
}

const char *msg_get_str(const msg_t *m, const char *chave, const char *padrao)
{
    const char *v = msg_get(m, chave);
    return v ? v : padrao;
}

long long msg_get_int(const msg_t *m, const char *chave, long long padrao)
{
    const char *v = msg_get(m, chave);
    if (!v || !*v) return padrao;
    char *fim;
    errno = 0;
    long long r = strtoll(v, &fim, 10);
    return (*fim || errno) ? padrao : r;
}

uint64_t msg_get_u64(const msg_t *m, const char *chave, uint64_t padrao)
{
    const char *v = msg_get(m, chave);
    if (!v || !*v) return padrao;
    char *fim;
    errno = 0;
    unsigned long long r = strtoull(v, &fim, 10);
    return (*fim || errno) ? padrao : (uint64_t)r;
}

static void chave_item(char *buf, size_t n, const char *prefixo, int i, const char *campo)
{
    snprintf(buf, n, "%s.%d.%s", prefixo, i, campo);
}

void msg_set_item(msg_t *m, const char *prefixo, int i, const char *campo, const char *valor)
{
    char k[160];
    chave_item(k, sizeof k, prefixo, i, campo);
    msg_set(m, k, valor);
}

void msg_setf_item(msg_t *m, const char *prefixo, int i, const char *campo, const char *fmt, ...)
{
    char buf[4096];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    msg_set_item(m, prefixo, i, campo, buf);
}

const char *msg_get_item(const msg_t *m, const char *prefixo, int i, const char *campo, const char *padrao)
{
    char k[160];
    chave_item(k, sizeof k, prefixo, i, campo);
    return msg_get_str(m, k, padrao);
}

long long msg_get_item_int(const msg_t *m, const char *prefixo, int i, const char *campo, long long padrao)
{
    char k[160];
    chave_item(k, sizeof k, prefixo, i, campo);
    return msg_get_int(m, k, padrao);
}

/* ------------------------------------------------------------ serialização */

char *msg_serializar(const msg_t *m, size_t *tamanho)
{
    size_t cap = 1;
    for (int i = 0; i < m->n; i++) cap += strlen(m->campos[i].chave) + 2 * strlen(m->campos[i].valor) + 2;
    char  *b = xmalloc(cap);
    size_t p = 0;
    for (int i = 0; i < m->n; i++) {
        for (const char *c = m->campos[i].chave; *c; c++)
            b[p++] = (*c == '=' || *c == '\n' || *c == '\r') ? '_' : *c;
        b[p++] = '=';
        for (const char *c = m->campos[i].valor; *c; c++) {
            if (*c == '\\')      { b[p++] = '\\'; b[p++] = '\\'; }
            else if (*c == '\n') { b[p++] = '\\'; b[p++] = 'n'; }
            else if (*c == '\r') { b[p++] = '\\'; b[p++] = 'r'; }
            else                 b[p++] = *c;
        }
        b[p++] = '\n';
    }
    b[p]     = '\0';
    *tamanho = p;
    return b;
}

int msg_desserializar(msg_t *m, const char *buf, size_t tamanho)
{
    msg_limpar(m);
    size_t i = 0;
    char  *valor = xmalloc(tamanho + 1);
    char  *chave = xmalloc(tamanho + 1);
    while (i < tamanho) {
        size_t inicio = i;
        while (i < tamanho && buf[i] != '\n') i++;
        size_t fim = i;
        if (i < tamanho) i++;
        if (fim > inicio && buf[fim - 1] == '\r') fim--;
        if (fim == inicio) continue;

        size_t igual = inicio;
        while (igual < fim && buf[igual] != '=') igual++;
        if (igual == fim) continue; /* linha sem '=': ignorada */

        memcpy(chave, buf + inicio, igual - inicio);
        chave[igual - inicio] = '\0';

        size_t v = 0;
        for (size_t j = igual + 1; j < fim; j++) {
            if (buf[j] == '\\' && j + 1 < fim) {
                char prox = buf[++j];
                if (prox == 'n')
                    valor[v++] = '\n';
                else if (prox == 'r')
                    valor[v++] = '\r';
                else
                    valor[v++] = prox;
            } else {
                valor[v++] = buf[j];
            }
        }
        valor[v] = '\0';
        msg_set(m, chave, valor);
    }
    free(valor);
    free(chave);
    return 0;
}

/* ------------------------------------------------------------ transporte */

char *msg_montar_quadro(const msg_t *m, size_t *tamanho)
{
    size_t tam;
    char  *corpo = msg_serializar(m, &tam);
    if (tam > MSG_TAMANHO_MAXIMO) {
        free(corpo);
        return NULL;
    }
    /* cabeçalho + corpo num único bloco: uma escrita só */
    char *quadro = xmalloc(tam + 4);
    quadro[0] = (char)((tam >> 24) & 0xFF); /* tamanho em big-endian */
    quadro[1] = (char)((tam >> 16) & 0xFF);
    quadro[2] = (char)((tam >> 8) & 0xFF);
    quadro[3] = (char)(tam & 0xFF);
    memcpy(quadro + 4, corpo, tam);
    free(corpo);
    *tamanho = tam + 4;
    return quadro;
}

long msg_tamanho_do_quadro(const unsigned char cab[4])
{
    size_t tam = ((size_t)cab[0] << 24) | ((size_t)cab[1] << 16) | ((size_t)cab[2] << 8) | cab[3];
    if (tam > MSG_TAMANHO_MAXIMO) return -1;
    return (long)tam;
}

int msg_enviar(sock_t s, const msg_t *m)
{
    size_t n;
    char  *quadro = msg_montar_quadro(m, &n);
    if (!quadro) return -1;
    int r = net_enviar_tudo(s, quadro, n);
    free(quadro);
    return r;
}

int msg_receber(sock_t s, msg_t *m)
{
    unsigned char cab[4];
    if (net_receber_tudo(s, cab, 4) != 0) return -1;
    long tam = msg_tamanho_do_quadro(cab);
    if (tam < 0) return -1;
    char *corpo = xmalloc((size_t)tam + 1);
    if (tam > 0 && net_receber_tudo(s, corpo, (size_t)tam) != 0) {
        free(corpo);
        return -1;
    }
    corpo[tam] = '\0';
    int r = msg_desserializar(m, corpo, (size_t)tam);
    free(corpo);
    return r;
}

/* ------------------------------------------------------------ arquivos */

int msg_salvar_arquivo(const msg_t *m, const char *caminho)
{
    char tmp[512];
    snprintf(tmp, sizeof tmp, "%s.tmp", caminho);
    FILE *f = fopen(tmp, "wb");
    if (!f) return -1;
    size_t tam;
    char  *corpo = msg_serializar(m, &tam);
    size_t escrito = fwrite(corpo, 1, tam, f);
    free(corpo);
    if (fflush(f) != 0 || escrito != tam) { fclose(f); return -1; }
    fclose(f);
    return plat_renomear(tmp, caminho);
}

int msg_carregar_arquivo(msg_t *m, const char *caminho)
{
    FILE *f = fopen(caminho, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long tam = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (tam < 0) { fclose(f); return -1; }
    char  *buf = xmalloc((size_t)tam + 1);
    size_t lido = fread(buf, 1, (size_t)tam, f);
    fclose(f);
    buf[lido] = '\0';
    int r = msg_desserializar(m, buf, lido);
    free(buf);
    return r;
}
