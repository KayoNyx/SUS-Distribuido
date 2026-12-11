#include "processo.h"

#include <stdio.h>
#include <string.h>

#ifdef _WIN32

static HANDLE g_job = NULL;

void processo_preparar_grupo(void)
{
    g_job = CreateJobObjectA(NULL, NULL);
    if (!g_job) return;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION info;
    memset(&info, 0, sizeof info);
    info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(g_job, JobObjectExtendedLimitInformation, &info, sizeof info);
}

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
    if (g_job) AssignProcessToJobObject(g_job, pi.hProcess);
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
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

void processo_preparar_grupo(void) {}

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
        prctl(PR_SET_PDEATHSIG, SIGTERM); /* morre junto com a demo */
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
