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
static char  g_cor[16]  = "";
static bool  g_console  = true;
static bool  g_cores    = false;
static FILE *g_arquivo  = NULL;

void log_iniciar(const char *nome, const char *cor, bool console, const char *arquivo, bool truncar)
{
    copiar(g_nome, sizeof g_nome, nome);
    copiar(g_cor, sizeof g_cor, cor);
    g_console = console;
    g_cores   = plat_eh_terminal();
    if (arquivo) g_arquivo = fopen(arquivo, truncar ? "w" : "a");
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

static const char *rotulo(log_tipo t, const char **cor)
{
    switch (t) {
    case L_OK:     *cor = "\x1b[32m";   return "OK";
    case L_AVISO:  *cor = "\x1b[33m";   return "AVISO";
    case L_ERRO:   *cor = "\x1b[1;31m"; return "ERRO";
    case L_SOCKET: *cor = "\x1b[1;34m"; return "SOCKET";
    case L_RPC:    *cor = "\x1b[1;35m"; return "RPC";
    case L_IPC:    *cor = "\x1b[1;36m"; return "IPC";
    case L_COTA:   *cor = "\x1b[93m";   return "COTA";
    default:       *cor = "\x1b[37m";   return "INFO";
    }
}

/* Largura visível de um texto UTF-8 (conta caracteres, não bytes). */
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
    const char *cor;
    const char *tag = rotulo(tipo, &cor);

    char espacos[32];
    int faltam = 27 - largura_utf8(g_nome);
    if (faltam < 1) faltam = 1;
    memset(espacos, ' ', (size_t)faltam);
    espacos[faltam] = '\0';

    char linha[2400];
    if (g_cores)
        snprintf(linha, sizeof linha, "\x1b[90m%s\x1b[0m %s%s\x1b[0m%s%s%-6s\x1b[0m %s\n",
                 hora, g_cor, g_nome, espacos, cor, tag, texto);
    else
        snprintf(linha, sizeof linha, "%s %s%s%-6s %s\n", hora, g_nome, espacos, tag, texto);

    pthread_mutex_lock(&g_mtx);
    if (g_console) {
        fputs(linha, stdout);
        fflush(stdout);
    }
    if (g_arquivo) {
        fprintf(g_arquivo, "%s %-6s %s\n", hora, tag, texto);
        fflush(g_arquivo);
    }
    pthread_mutex_unlock(&g_mtx);
}
