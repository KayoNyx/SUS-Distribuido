#include "ipc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
/* ======================================================= Windows: Named Pipes */

#ifndef PIPE_REJECT_REMOTE_CLIENTS
#  define PIPE_REJECT_REMOTE_CLIENTS 0x00000008
#endif

struct ipc_servidor {
    char   caminho[256];
    HANDLE pendente; /* instância já criada, esperando o próximo cliente */
    bool   primeira;
};

struct ipc_conexao {
    HANDLE h;
    bool   lado_servidor;
};

const char *ipc_mecanismo(void) { return "Named Pipe (Windows)"; }

static HANDLE nova_instancia(ipc_servidor *s)
{
    DWORD abertura = PIPE_ACCESS_DUPLEX | (s->primeira ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0);
    HANDLE h = CreateNamedPipeA(s->caminho, abertura,
                                PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                                PIPE_UNLIMITED_INSTANCES, 65536, 65536, 0, NULL);
    if (h != INVALID_HANDLE_VALUE) s->primeira = false;
    return h;
}

ipc_servidor *ipc_servidor_criar(const char *nome)
{
    ipc_servidor *s = xmalloc(sizeof *s);
    snprintf(s->caminho, sizeof s->caminho, "\\\\.\\pipe\\%s", nome);
    s->primeira = true;
    s->pendente = nova_instancia(s); /* o pipe passa a existir já aqui */
    if (s->pendente == INVALID_HANDLE_VALUE) {
        free(s);
        return NULL;
    }
    return s;
}

ipc_conexao *ipc_servidor_aceitar(ipc_servidor *s)
{
    if (s->pendente == INVALID_HANDLE_VALUE) {
        s->pendente = nova_instancia(s);
        if (s->pendente == INVALID_HANDLE_VALUE) return NULL;
    }
    HANDLE h  = s->pendente;
    BOOL   ok = ConnectNamedPipe(h, NULL) ? TRUE : (GetLastError() == ERROR_PIPE_CONNECTED);
    s->pendente = nova_instancia(s); /* já prepara a instância do próximo cliente */
    if (!ok) {
        CloseHandle(h);
        return NULL;
    }
    ipc_conexao *c = xmalloc(sizeof *c);
    c->h = h;
    c->lado_servidor = true;
    return c;
}

ipc_conexao *ipc_conectar(const char *nome, int timeout_ms)
{
    char caminho[256];
    snprintf(caminho, sizeof caminho, "\\\\.\\pipe\\%s", nome);
    int64_t limite = plat_agora_ms() + timeout_ms;
    for (;;) {
        HANDLE h = CreateFileA(caminho, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            ipc_conexao *c = xmalloc(sizeof *c);
            c->h = h;
            c->lado_servidor = false;
            return c;
        }
        DWORD erro = GetLastError();
        if (plat_agora_ms() >= limite) return NULL;
        if (erro == ERROR_PIPE_BUSY) WaitNamedPipeA(caminho, 200);
        else plat_dormir_ms(50);
    }
}

static int pipe_escrever(HANDLE h, const char *p, size_t n)
{
    while (n > 0) {
        DWORD escrito = 0;
        if (!WriteFile(h, p, (DWORD)n, &escrito, NULL) || escrito == 0) return -1;
        p += escrito;
        n -= escrito;
    }
    return 0;
}

static int pipe_ler(HANDLE h, void *buf, size_t n)
{
    char *p = buf;
    while (n > 0) {
        DWORD lido = 0;
        if (!ReadFile(h, p, (DWORD)n, &lido, NULL) || lido == 0) return -1;
        p += lido;
        n -= lido;
    }
    return 0;
}

/* Mesmo quadro do socket (tamanho + corpo), mas lido e escrito com ReadFile/WriteFile. */
int ipc_enviar(ipc_conexao *c, const msg_t *m)
{
    size_t n;
    char  *quadro = msg_montar_quadro(m, &n);
    if (!quadro) return -1;
    int r = pipe_escrever(c->h, quadro, n);
    free(quadro);
    return r;
}

int ipc_receber(ipc_conexao *c, msg_t *m)
{
    unsigned char cab[4];
    if (pipe_ler(c->h, cab, 4) != 0) return -1;
    long tam = msg_tamanho_do_quadro(cab);
    if (tam < 0) return -1;
    char *corpo = xmalloc((size_t)tam + 1);
    if (tam > 0 && pipe_ler(c->h, corpo, (size_t)tam) != 0) {
        free(corpo);
        return -1;
    }
    corpo[tam] = '\0';
    int r = msg_desserializar(m, corpo, (size_t)tam);
    free(corpo);
    return r;
}

void ipc_fechar(ipc_conexao *c)
{
    if (!c) return;
    if (c->lado_servidor) DisconnectNamedPipe(c->h);
    CloseHandle(c->h);
    free(c);
}

#else
/* ================================================ Linux: Unix Domain Sockets */

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

struct ipc_servidor {
    int  fd;
    char caminho[108];
};

struct ipc_conexao {
    int fd;
};

const char *ipc_mecanismo(void) { return "Unix Domain Socket (Linux)"; }

static void montar_endereco(const char *nome, struct sockaddr_un *sa, char *caminho, size_t n)
{
    snprintf(caminho, n, "/tmp/%s.sock", nome);
    memset(sa, 0, sizeof *sa);
    sa->sun_family = AF_UNIX;
    copiar(sa->sun_path, sizeof sa->sun_path, caminho);
}

ipc_servidor *ipc_servidor_criar(const char *nome)
{
    ipc_servidor *s = xmalloc(sizeof *s);
    struct sockaddr_un sa;
    montar_endereco(nome, &sa, s->caminho, sizeof s->caminho);
    unlink(s->caminho);
    s->fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (s->fd < 0 || bind(s->fd, (struct sockaddr *)&sa, sizeof sa) != 0 || listen(s->fd, 32) != 0) {
        if (s->fd >= 0) close(s->fd);
        free(s);
        return NULL;
    }
    return s;
}

ipc_conexao *ipc_servidor_aceitar(ipc_servidor *s)
{
    int fd = accept(s->fd, NULL, NULL);
    if (fd < 0) return NULL;
    ipc_conexao *c = xmalloc(sizeof *c);
    c->fd = fd;
    return c;
}

ipc_conexao *ipc_conectar(const char *nome, int timeout_ms)
{
    struct sockaddr_un sa;
    char caminho[108];
    montar_endereco(nome, &sa, caminho, sizeof caminho);
    int64_t limite = plat_agora_ms() + timeout_ms;
    for (;;) {
        int fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd >= 0 && connect(fd, (struct sockaddr *)&sa, sizeof sa) == 0) {
            ipc_conexao *c = xmalloc(sizeof *c);
            c->fd = fd;
            return c;
        }
        if (fd >= 0) close(fd);
        if (plat_agora_ms() >= limite) return NULL;
        plat_dormir_ms(50);
    }
}

/* No Linux o Unix Domain Socket é um socket: usa as mesmas funções do TCP. */
int ipc_enviar(ipc_conexao *c, const msg_t *m) { return msg_enviar(c->fd, m); }
int ipc_receber(ipc_conexao *c, msg_t *m) { return msg_receber(c->fd, m); }

void ipc_fechar(ipc_conexao *c)
{
    if (!c) return;
    close(c->fd);
    free(c);
}

#endif
