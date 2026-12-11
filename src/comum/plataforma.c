#include "plataforma.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#  include <direct.h>
#  include <io.h>
#  include <process.h>
#else
#  include <sys/stat.h>
#  include <unistd.h>
#endif

void plat_dormir_ms(int ms)
{
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L };
    nanosleep(&ts, NULL);
#endif
}

int64_t plat_agora_ms(void)
{
#ifdef _WIN32
    return (int64_t)GetTickCount64();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
#endif
}

int plat_criar_pasta(const char *caminho)
{
#ifdef _WIN32
    if (_mkdir(caminho) == 0) return 0;
#else
    if (mkdir(caminho, 0755) == 0) return 0;
#endif
    return errno == EEXIST ? 0 : -1;
}

int plat_renomear(const char *de, const char *para)
{
#ifdef _WIN32
    return MoveFileExA(de, para, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) ? 0 : -1;
#else
    return rename(de, para);
#endif
}

int plat_remover(const char *caminho)
{
    return remove(caminho);
}

int plat_ir_para_raiz_do_projeto(void)
{
    char caminho[1024];
#ifdef _WIN32
    DWORD n = GetModuleFileNameA(NULL, caminho, (DWORD)sizeof caminho);
    if (n == 0 || n >= sizeof caminho) return -1;
#else
    ssize_t n = readlink("/proc/self/exe", caminho, sizeof caminho - 1);
    if (n <= 0) return -1;
    caminho[n] = '\0';
#endif
    for (char *p = caminho; *p; p++)
        if (*p == '\\') *p = '/';

    char *barra = strrchr(caminho, '/'); /* tira o nome do executável */
    if (!barra) return -1;
    *barra = '\0';
    barra = strrchr(caminho, '/');       /* se estiver em .../bin, sobe um nível */
    if (barra && strcmp(barra + 1, "bin") == 0) *barra = '\0';

    char teste[1200];
    snprintf(teste, sizeof teste, "%s/config/rede.conf", caminho);
    FILE *f = fopen(teste, "r");
    if (!f) return -1; /* executável fora do projeto: mantém o diretório atual */
    fclose(f);
#ifdef _WIN32
    return _chdir(caminho);
#else
    return chdir(caminho);
#endif
}

void plat_preparar_console(void)
{
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD modo = 0;
    if (h != INVALID_HANDLE_VALUE && GetConsoleMode(h, &modo))
        SetConsoleMode(h, modo | 0x0004 /* ENABLE_VIRTUAL_TERMINAL_PROCESSING */);
#endif
}

bool plat_eh_terminal(void)
{
#ifdef _WIN32
    return _isatty(_fileno(stdout)) != 0;
#else
    return isatty(fileno(stdout)) != 0;
#endif
}

int plat_thread(void *(*fn)(void *), void *arg)
{
    pthread_t t;
    if (pthread_create(&t, NULL, fn, arg) != 0) return -1;
    pthread_detach(t);
    return 0;
}

int plat_pid(void)
{
#ifdef _WIN32
    return _getpid();
#else
    return (int)getpid();
#endif
}

/* SplitMix64: gerador simples e de boa qualidade para chaves de atendimento. */
uint64_t plat_aleatorio(void)
{
    static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
    static uint64_t estado = 0;
    pthread_mutex_lock(&mtx);
    if (estado == 0)
        estado = (uint64_t)time(NULL) ^ ((uint64_t)plat_pid() << 32) ^ (uint64_t)plat_agora_ms();
    uint64_t z = (estado += 0x9E3779B97F4A7C15ull);
    pthread_mutex_unlock(&mtx);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

static void sem_memoria(void)
{
    fprintf(stderr, "Erro fatal: memória insuficiente\n");
    exit(2);
}

void *xmalloc(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (!p) sem_memoria();
    return p;
}

void *xrealloc(void *p, size_t n)
{
    void *q = realloc(p, n ? n : 1);
    if (!q) sem_memoria();
    return q;
}

char *xstrdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *d = xmalloc(n);
    memcpy(d, s, n);
    return d;
}

void copiar(char *dst, size_t n, const char *src)
{
    if (n == 0) return;
    if (!src) src = "";
    size_t len = strlen(src);
    if (len >= n) len = n - 1;
    memcpy(dst, src, len);
    dst[len] = '\0';
}

bool igual_sem_caixa(const char *a, const char *b)
{
    if (!a || !b) return false;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
        a++;
        b++;
    }
    return *a == *b;
}
