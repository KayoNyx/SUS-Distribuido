/*
 * protocolo.h - Contratos de comunicação entre os níveis.
 *
 *  1) SOCKET (Estado <-> Federal): mensagens com campo "tipo".
 *
 *     Estado -> Federal
 *       REGISTRAR_ESTADO        estado avisa que está online
 *       NOTIFICAR_ATENDIMENTO   cidadão de OUTRO estado foi atendido aqui
 *       VALIDAR_CIDADAO         pede ao Federal para validar ID/CPF de outro estado
 *     Federal -> Estado
 *       CONSULTAR_PENDENCIAS    "você tem atendimentos pendentes?"
 *          resposta LIMPO                       (nada pendente)
 *          resposta COM_PENDENCIAS quantidade=N (cabeçalho / token inicial)
 *            + N mensagens PENDENCIA            (itens adicionais)
 *            + FIM_PENDENCIAS
 *          Federal confirma com CONFIRMAR_RECEBIMENTO; só então o Estado
 *          apaga as pendências (nada se perde se a conexão cair no meio).
 *       DISTRIBUIR_COTAS        lote do mês + ajustes por município
 *       ENCAMINHAR_NOTIFICACAO  repassa aviso ao estado de origem do cidadão
 *       VALIDAR_CIDADAO         repassa a validação ao estado de origem
 *     Painel/Demo -> Federal
 *       ADMIN_VIRAR_MES, ADMIN_STATUS
 *
 *  2) RPC (Município <-> Estado): procedimentos "estado.*" e "municipio.*".
 *     As funções stub_* abaixo são os STUBS do cliente: escondem o
 *     empacotamento dos argumentos e a chamada de rede.
 *
 *  3) IPC (Cidadão <-> Município): mensagens ATENDER, ESTOQUE, HISTORICO.
 */
#ifndef SUS_PROTOCOLO_H
#define SUS_PROTOCOLO_H

#include "config.h"
#include "msg.h"

#define TIMEOUT_PADRAO_MS 8000

/* ---------- nomes para os logs ---------- */
void nome_estado(int ie, char *buf, size_t n);              /* "ESTADO-MG" */
void nome_municipio(int ie, int codigo, char *buf, size_t n); /* "MG-02 Araguari" */

/* ---------- Socket: requisição simples (conecta, envia, recebe, fecha) ---------- */
int  socket_requisicao(const char *destino, const char *host, int porta,
                       const msg_t *req, msg_t *res, int timeout_ms);

/* ---------- evento de atendimento ---------- */
typedef struct {
    char evento[48];   /* identificador único, ex.: MG-02-M1-0003 */
    char cidadao[24];  /* ID de 64 bits em texto decimal */
    int  tipo;         /* TIPO_VACINA / TIPO_CONSULTA */
    char servico[24];
    int  mes;
    int  uf_atendeu;   /* código (5 bits) do estado que atendeu */
    int  mun_atendeu;
} evento_t;

void evento_para_msg(const evento_t *ev, msg_t *m);
void evento_de_msg(const msg_t *m, evento_t *ev);

/* ---------- STUBS: procedimentos do ESTADO (chamados pelo Município) ---------- */
typedef struct {
    int  valido; /* 1 = sim, 0 = não, -1 = não foi possível verificar */
    char nome[80];
    char municipio[64];
    char motivo[160];
} validacao_t;

typedef struct {
    int  encontrado;
    int  destino;
    char destino_nome[64];
    int  distancia_km;
    char rota[256];
    char chave[48];
    char motivo[160];
} indicacao_t;

int stub_estado_validar_cidadao(int ie, const char *id, const char *cpf, validacao_t *out);
int stub_estado_notificar_atendimento(int ie, const evento_t *ev);
int stub_estado_indicar_municipio(int ie, int municipio, int tipo, const char *servico, indicacao_t *out);
int stub_estado_consumir_chave(int ie, const char *chave, int municipio, int tipo, const char *servico,
                               bool *aceita, char *motivo, size_t n_motivo);

/* ---------- STUBS: procedimentos do MUNICÍPIO (chamados pelo Estado) ---------- */
int stub_municipio_receber_cota(int ie, int mun, int mes, int vacina, int consulta,
                                int n_ajustes, char motivos[][200]);
int stub_municipio_registrar_historico(int ie, int mun, const char *texto);
int stub_municipio_consultar_estoque(int ie, int mun, bool silencioso, int *mes, int estoque[N_TIPOS]);

#endif
