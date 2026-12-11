/*
 * plataforma.h - Tudo o que muda entre Windows e Linux fica isolado aqui.
 *
 * O resto do projeto usa apenas estas funções, então o mesmo código-fonte
 * compila no Windows (MinGW/GCC) e no Linux (GCC) sem alterações.
 */
#ifndef SUS_PLATAFORMA_H
#define SUS_PLATAFORMA_H

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef _WIN32_WINNT
#    define _WIN32_WINNT 0x0601 /* Windows 7 ou superior */
#  endif
#  include <winsock2.h>  /* precisa vir antes de windows.h */
#  include <ws2tcpip.h>
#  include <windows.h>
#  define SUS_EXE ".exe"
#else
#  define SUS_EXE ""
#endif

#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <inttypes.h>

/* Verificação de formato do printf compatível com MinGW e Linux. */
#if defined(__MINGW_PRINTF_FORMAT)
#  define SUS_FMT(a, b) __attribute__((format(__MINGW_PRINTF_FORMAT, a, b)))
#elif defined(__GNUC__)
#  define SUS_FMT(a, b) __attribute__((format(printf, a, b)))
#else
#  define SUS_FMT(a, b)
#endif

/* ---- tempo ---- */
void     plat_dormir_ms(int ms);
int64_t  plat_agora_ms(void);

/* ---- arquivos e pastas ---- */
int      plat_criar_pasta(const char *caminho);
int      plat_renomear(const char *de, const char *para);
int      plat_remover(const char *caminho);
/* Muda o diretório atual para a raiz do projeto (pasta que contém config/). */
int      plat_ir_para_raiz_do_projeto(void);

/* ---- console ---- */
void     plat_preparar_console(void); /* UTF-8 + cores ANSI no Windows */
bool     plat_eh_terminal(void);

/* ---- threads ---- */
int      plat_thread(void *(*fn)(void *), void *arg); /* cria thread "solta" */

/* ---- diversos ---- */
int      plat_pid(void);
uint64_t plat_aleatorio(void);

/* ---- memória e texto (abortam se faltar memória) ---- */
void    *xmalloc(size_t n);
void    *xrealloc(void *p, size_t n);
char    *xstrdup(const char *s);
void     copiar(char *dst, size_t n, const char *src); /* strncpy seguro */
bool     igual_sem_caixa(const char *a, const char *b);

/* Cresce um vetor dinâmico quando ele está cheio. */
#define VEC_GARANTIR(vetor, n, cap)                                              \
    do {                                                                         \
        if ((n) >= (cap)) {                                                      \
            (cap) = (cap) ? (cap) * 2 : 16;                                      \
            (vetor) = xrealloc((vetor), (size_t)(cap) * sizeof *(vetor));        \
        }                                                                        \
    } while (0)

#endif
