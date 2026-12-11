#include "net.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#  include <arpa/inet.h>
#  include <fcntl.h>
#  include <netdb.h>
#  include <netinet/in.h>
#  include <netinet/tcp.h>
#  include <signal.h>
#  include <sys/select.h>
#  include <sys/socket.h>
#  include <sys/time.h>
#  include <unistd.h>
#  define MSG_FLAGS MSG_NOSIGNAL
#else
#  define MSG_FLAGS 0
#endif

int net_iniciar(void)
{
#ifdef _WIN32
    WSADATA w;
    return WSAStartup(MAKEWORD(2, 2), &w) == 0 ? 0 : -1;
#else
    signal(SIGPIPE, SIG_IGN);
    return 0;
#endif
}

static int resolver(const char *host, int porta, struct sockaddr_in *sa)
{
    memset(sa, 0, sizeof *sa);
    sa->sin_family = AF_INET;
    sa->sin_port   = htons((uint16_t)porta);
    if (!host || !*host || strcmp(host, "0.0.0.0") == 0) {
        sa->sin_addr.s_addr = htonl(INADDR_ANY);
        return 0;
    }
    if (inet_pton(AF_INET, host, &sa->sin_addr) == 1) return 0;

    struct addrinfo dica, *res = NULL;
    memset(&dica, 0, sizeof dica);
    dica.ai_family   = AF_INET;
    dica.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, NULL, &dica, &res) != 0 || !res) return -1;
    sa->sin_addr = ((struct sockaddr_in *)res->ai_addr)->sin_addr;
    freeaddrinfo(res);
    return 0;
}

void net_fechar(sock_t s)
{
    if (s == SOCK_INVALIDO) return;
#ifdef _WIN32
    closesocket(s);
#else
    close(s);
#endif
}

sock_t net_escutar(const char *host, int porta)
{
    struct sockaddr_in sa;
    if (resolver(host, porta, &sa) != 0) return SOCK_INVALIDO;
    sock_t s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == SOCK_INVALIDO) return s;
#ifndef _WIN32
    int um = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &um, sizeof um);
#endif
    if (bind(s, (struct sockaddr *)&sa, sizeof sa) != 0 || listen(s, 64) != 0) {
        net_fechar(s);
        return SOCK_INVALIDO;
    }
    return s;
}

sock_t net_aceitar(sock_t servidor)
{
    return accept(servidor, NULL, NULL);
}

static void modo_nao_bloqueante(sock_t s, bool ligado)
{
#ifdef _WIN32
    u_long v = ligado ? 1 : 0;
    ioctlsocket(s, FIONBIO, &v);
#else
    int f = fcntl(s, F_GETFL, 0);
    fcntl(s, F_SETFL, ligado ? (f | O_NONBLOCK) : (f & ~O_NONBLOCK));
#endif
}

void net_timeout(sock_t s, int ms)
{
#ifdef _WIN32
    DWORD t = (DWORD)ms;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&t, sizeof t);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&t, sizeof t);
#else
    struct timeval tv = { ms / 1000, (ms % 1000) * 1000 };
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
#endif
}

/* connect() com limite de tempo (não fica preso se o outro lado não existe). */
sock_t net_conectar(const char *host, int porta, int timeout_ms)
{
    struct sockaddr_in sa;
    if (resolver(host, porta, &sa) != 0) return SOCK_INVALIDO;
    sock_t s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == SOCK_INVALIDO) return s;

    modo_nao_bloqueante(s, true);
    if (connect(s, (struct sockaddr *)&sa, sizeof sa) != 0) {
#ifdef _WIN32
        if (WSAGetLastError() != WSAEWOULDBLOCK) { net_fechar(s); return SOCK_INVALIDO; }
#else
        if (errno != EINPROGRESS) { net_fechar(s); return SOCK_INVALIDO; }
#endif
        fd_set escrita, excecao;
        FD_ZERO(&escrita);
        FD_ZERO(&excecao);
        FD_SET(s, &escrita);
        FD_SET(s, &excecao);
        struct timeval tv = { timeout_ms / 1000, (timeout_ms % 1000) * 1000 };
        int r = select((int)s + 1, NULL, &escrita, &excecao, &tv);
        if (r <= 0 || FD_ISSET(s, &excecao)) { net_fechar(s); return SOCK_INVALIDO; }
        int erro = 0;
        socklen_t tam = sizeof erro;
        getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&erro, &tam);
        if (erro != 0) { net_fechar(s); return SOCK_INVALIDO; }
    }
    modo_nao_bloqueante(s, false);

    int um = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&um, sizeof um);
    net_timeout(s, 15000);
    return s;
}

int net_enviar_tudo(sock_t s, const void *buf, size_t n)
{
    const char *p = buf;
    while (n > 0) {
        int fatia = n > 65536 ? 65536 : (int)n;
        int r = send(s, p, fatia, MSG_FLAGS);
        if (r <= 0) return -1;
        p += r;
        n -= (size_t)r;
    }
    return 0;
}

int net_receber_tudo(sock_t s, void *buf, size_t n)
{
    char *p = buf;
    while (n > 0) {
        int fatia = n > 65536 ? 65536 : (int)n;
        int r = recv(s, p, fatia, 0);
        if (r <= 0) return -1;
        p += r;
        n -= (size_t)r;
    }
    return 0;
}

bool net_porta_ativa(const char *host, int porta)
{
    sock_t s = net_conectar(host, porta, 300);
    if (s == SOCK_INVALIDO) return false;
    net_fechar(s);
    return true;
}

/* ---------------------------------------------------------------- servidor */

typedef struct {
    sock_t       escuta;
    net_tratador tratador;
    void        *ctx;
} servidor_t;

typedef struct {
    sock_t       cliente;
    net_tratador tratador;
    void        *ctx;
} conexao_t;

static void *thread_conexao(void *arg)
{
    conexao_t *c = arg;
    net_timeout(c->cliente, 30000);
    c->tratador(c->cliente, c->ctx);
    net_fechar(c->cliente);
    free(c);
    return NULL;
}

static void *thread_aceitar(void *arg)
{
    servidor_t *srv = arg;
    for (;;) {
        sock_t cli = net_aceitar(srv->escuta);
        if (cli == SOCK_INVALIDO) {
            plat_dormir_ms(20);
            continue;
        }
        conexao_t *c = xmalloc(sizeof *c);
        c->cliente  = cli;
        c->tratador = srv->tratador;
        c->ctx      = srv->ctx;
        if (plat_thread(thread_conexao, c) != 0) {
            net_fechar(cli);
            free(c);
        }
    }
    return NULL;
}

int net_servidor_iniciar(const char *host, int porta, net_tratador tratador, void *ctx)
{
    sock_t s = SOCK_INVALIDO;
    /* Tenta por alguns segundos: a porta pode estar sendo liberada por um
     * processo que acabou de ser reiniciado. */
    for (int tentativa = 0; tentativa < 50 && s == SOCK_INVALIDO; tentativa++) {
        s = net_escutar(host, porta);
        if (s == SOCK_INVALIDO) plat_dormir_ms(100);
    }
    if (s == SOCK_INVALIDO) return -1;
    servidor_t *srv = xmalloc(sizeof *srv);
    srv->escuta   = s;
    srv->tratador = tratador;
    srv->ctx      = ctx;
    if (plat_thread(thread_aceitar, srv) != 0) {
        net_fechar(s);
        free(srv);
        return -1;
    }
    return 0;
}
