#include "processo.h"

#include <stdio.h>
#include <string.h>

#ifdef _WIN32

int processo_iniciar(processo_t *p, const char *programa, const char *const args[])
{
    char exe[256], linha[1024];
    snprintf(exe, sizeof exe, "bin\\%s.exe", programa);
    snprintf(linha, sizeof linha, "\"%s\"", exe);
    for (int i = 0; args && args[i]; i++) {
        size_t n = strlen(linha);
        snprintf(linha + n, sizeof linha - n, " \"%s\"", args[i]);
    }
    STARTUPINFOA        si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    memset(&pi, 0, sizeof pi);
    if (!CreateProcessA(exe, linha, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        p->ativo = false;
        return -1;
    }
    CloseHandle(pi.hThread);
    p->h     = pi.hProcess;
    p->ativo = true;
    return 0;
}

void processo_encerrar(processo_t *p)
{
    if (!p->ativo) return;
    TerminateProcess(p->h, 0);
    WaitForSingleObject(p->h, 5000);
    CloseHandle(p->h);
    p->ativo = false;
}

#else

#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

int processo_iniciar(processo_t *p, const char *programa, const char *const args[])
{
    char exe[256];
    snprintf(exe, sizeof exe, "bin/%s", programa);
    const char *argv[32];
    int n = 0;
    argv[n++] = exe;
    for (int i = 0; args && args[i] && n < 31; i++) argv[n++] = args[i];
    argv[n] = NULL;
    pid_t pid = fork();
    if (pid < 0) { p->ativo = false; return -1; }
    if (pid == 0) {
        execv(exe, (char *const *)argv);
        _exit(127);
    }
    p->pid   = pid;
    p->ativo = true;
    return 0;
}

void processo_encerrar(processo_t *p)
{
    if (!p->ativo) return;
    kill(p->pid, SIGKILL);
    waitpid(p->pid, NULL, 0);
    p->ativo = false;
}

#endif
