#include "log.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#ifndef _WIN32
#  include <sys/time.h>
#endif

static pthread_mutex_t g_mtx = PTHREAD_MUTEX_INITIALIZER;
static char  g_nome[48] = "?";
static bool  g_console  = true;
static FILE *g_arquivo  = NULL;

void log_iniciar(const char *nome, bool console, const char *arquivo, bool truncar)
{
    copiar(g_nome, sizeof g_nome, nome);
    g_console = console;
    if (arquivo) {
        if (truncar)
            g_arquivo = fopen(arquivo, "w");
        else
            g_arquivo = fopen(arquivo, "a");
    }
}

static void hora_atual(char *buf, size_t n)
{
#ifdef _WIN32
    SYSTEMTIME st;
    GetLocalTime(&st);
    snprintf(buf, n, "%02d:%02d:%02d.%03d", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
#else
    struct timeval tv;
    gettimeofday(&tv, NULL);
    struct tm tm;
    localtime_r(&tv.tv_sec, &tm);
    snprintf(buf, n, "%02d:%02d:%02d.%03d", tm.tm_hour, tm.tm_min, tm.tm_sec, (int)(tv.tv_usec / 1000));
#endif
}

static const char *rotulo(log_tipo t)
{
    switch (t) {
    case L_OK:     return "OK";
    case L_AVISO:  return "AVISO";
    case L_ERRO:   return "ERRO";
    case L_SOCKET: return "SOCKET";
    case L_RPC:    return "RPC";
    case L_IPC:    return "IPC";
    case L_COTA:   return "COTA";
    default:       return "INFO";
    }
}

/* Quantas colunas o texto ocupa na tela. Em UTF-8, "â" tem 2 bytes mas
 * ocupa 1 coluna: só contamos os bytes que começam um caractere. */
static int largura_utf8(const char *s)
{
    int n = 0;
    for (; *s; s++)
        if (((unsigned char)*s & 0xC0) != 0x80) n++;
    return n;
}

void log_msg(log_tipo tipo, const char *fmt, ...)
{
    char texto[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(texto, sizeof texto, fmt, ap);
    va_end(ap);

    char hora[32];
    hora_atual(hora, sizeof hora);
    const char *tag = rotulo(tipo);

    pthread_mutex_lock(&g_mtx);
    if (g_console) {
        /* Os 23 processos escrevem no mesmo console. A linha é montada
         * inteira antes e escrita de uma vez só; com printf direto, cada
         * pedaço sai separado e as linhas de processos diferentes se misturam. */
        /* completa o nome com espaços até 27 colunas (%-26s contaria bytes) */
        char espacos[32];
        int  faltam = 27 - largura_utf8(g_nome);
        if (faltam < 1) faltam = 1;
        memset(espacos, ' ', (size_t)faltam);
        espacos[faltam] = '\0';
        char linha[2200];
        snprintf(linha, sizeof linha, "%s %s%s%-6s %s\n", hora, g_nome, espacos, tag, texto);
        fputs(linha, stdout);
        fflush(stdout);
    }
    if (g_arquivo) {
        fprintf(g_arquivo, "%s %-6s %s\n", hora, tag, texto);
        fflush(g_arquivo);
    }
    pthread_mutex_unlock(&g_mtx);
}
