/*
 * processo.h - Iniciar e encerrar os processos do sistema (usado pela demo).
 */
#ifndef SUS_PROCESSO_H
#define SUS_PROCESSO_H

#include "plataforma.h"

#ifndef _WIN32
#  include <sys/types.h>
#endif

typedef struct {
#ifdef _WIN32
    HANDLE h;
#else
    pid_t pid;
#endif
    bool ativo;
} processo_t;

/* programa: nome em bin/ sem extensão (ex.: "municipio"); args termina com NULL. */
int  processo_iniciar(processo_t *p, const char *programa, const char *const args[]);
void processo_encerrar(processo_t *p);
/* Faz os processos filhos morrerem junto se a demo for fechada. */
void processo_preparar_grupo(void);

#endif
