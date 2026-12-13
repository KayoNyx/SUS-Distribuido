#include "dados.h"

#include <string.h>

/* Códigos das UFs nos 5 bits do ID: ordem alfabética das siglas (1..27). */
static const char *UFS[28] = {
    "??", "AC", "AL", "AM", "AP", "BA", "CE", "DF", "ES", "GO", "MA", "MG", "MS", "MT", "PA",
    "PB", "PE", "PI", "PR", "RJ", "RN", "RO", "RR", "RS", "SC", "SE", "SP", "TO"
};

/* ------------------------------------------------------------------ Goiás */
static const municipio_info MUN_GO[] = {
    {  1, "Goiânia",              V_TODAS,                                E_TODAS },
    {  2, "Aparecida de Goiânia", V_BASICAS | V_HEPATITE_B,               E_BASICAS | E_ORTOPEDIA },
    {  3, "Anápolis",             V_TODAS,                                E_BASICAS | E_CARDIOLOGIA | E_ORTOPEDIA },
    {  4, "Senador Canedo",       V_BASICAS,                              E_BASICAS },
    {  5, "Trindade",             V_BASICAS,                              E_BASICAS },
    {  6, "Rio Verde",            V_TODAS,                                E_BASICAS | E_CARDIOLOGIA | E_ORTOPEDIA },
    {  7, "Jataí",                V_BASICAS | V_FEBRE_AMARELA,            E_BASICAS },
    {  8, "Itumbiara",            V_BASICAS | V_FEBRE_AMARELA,            E_BASICAS | E_ORTOPEDIA },
    {  9, "Caldas Novas",         V_BASICAS,                              E_BASICAS },
    { 10, "Catalão",              V_BASICAS | V_HEPATITE_B,               E_BASICAS | E_CARDIOLOGIA },
};

/* Distâncias aproximadas, apenas para a simulação. */
static const estrada_info EST_GO[] = {
    { 1, 2, 18 },  { 1, 4, 20 },  { 1, 5, 25 },  { 1, 3, 55 },  { 2, 4, 22 },
    { 3, 4, 50 },  { 1, 6, 230 }, { 6, 7, 90 },  { 1, 8, 205 }, { 2, 9, 165 },
    { 8, 9, 150 }, { 9, 10, 110 }, { 8, 6, 200 },
};

/* ------------------------------------------------------------ Minas Gerais */
static const municipio_info MUN_MG[] = {
    {  1, "Uberlândia",      V_TODAS,                     E_TODAS },
    {  2, "Araguari",        V_BASICAS,                   E_BASICAS },
    {  3, "Uberaba",         V_TODAS,                     E_BASICAS | E_CARDIOLOGIA | E_ORTOPEDIA },
    {  4, "Ituiutaba",       V_BASICAS,                   E_BASICAS | E_ORTOPEDIA },
    {  5, "Monte Carmelo",   V_BASICAS,                   E_BASICAS },
    {  6, "Patrocínio",      V_BASICAS | V_HEPATITE_B,    E_BASICAS | E_ORTOPEDIA },
    {  7, "Araxá",           V_BASICAS | V_FEBRE_AMARELA, E_BASICAS | E_CARDIOLOGIA },
    {  8, "Patos de Minas",  V_TODAS,                     E_BASICAS | E_CARDIOLOGIA | E_ORTOPEDIA },
    {  9, "Belo Horizonte",  V_TODAS,                     E_TODAS },
    { 10, "Divinópolis",     V_BASICAS | V_HEPATITE_B,    E_BASICAS | E_CARDIOLOGIA | E_ORTOPEDIA },
};

static const estrada_info EST_MG[] = {
    { 1, 2, 35 },  { 1, 3, 105 }, { 1, 4, 135 }, { 1, 5, 95 },  { 2, 5, 110 },
    { 5, 6, 60 },  { 3, 7, 120 }, { 7, 6, 95 },  { 6, 8, 75 },  { 8, 9, 415 },
    { 7, 10, 265 }, { 10, 9, 120 },
};

const int N_ESTADOS = 2;

const estado_info ESTADOS[MAX_ESTADOS] = {
    { 9,  "GO", "Goiás",        10, MUN_GO, (int)(sizeof EST_GO / sizeof EST_GO[0]), EST_GO },
    { 11, "MG", "Minas Gerais", 10, MUN_MG, (int)(sizeof EST_MG / sizeof EST_MG[0]), EST_MG },
};

/* ------------------------------------------------------------ serviços */
static const char *VACINAS[N_SERVICOS]        = { "gripe", "covid19", "febre_amarela", "hepatite_b", "triplice_viral" };
static const char *ESPECIALIDADES[N_SERVICOS] = { "clinico_geral", "pediatria", "cardiologia", "ortopedia", "dermatologia" };

const char *tipo_nome(int tipo)
{
    if (tipo == TIPO_VACINA) return "VACINA";
    if (tipo == TIPO_CONSULTA) return "CONSULTA";
    return "?";
}

int tipo_de_texto(const char *txt)
{
    if (igual_sem_caixa(txt, "VACINA")) return TIPO_VACINA;
    if (igual_sem_caixa(txt, "CONSULTA")) return TIPO_CONSULTA;
    return -1;
}

const char *servico_nome(int tipo, int indice)
{
    if (indice < 0 || indice >= N_SERVICOS) return NULL;
    return tipo == TIPO_VACINA ? VACINAS[indice] : ESPECIALIDADES[indice];
}

unsigned servico_bit(int tipo, const char *nome)
{
    if (!nome || (tipo != TIPO_VACINA && tipo != TIPO_CONSULTA)) return 0;
    for (int i = 0; i < N_SERVICOS; i++)
        if (igual_sem_caixa(servico_nome(tipo, i), nome)) return 1u << i;
    return 0;
}

bool municipio_oferece(const municipio_info *m, int tipo, const char *servico)
{
    unsigned bit = servico_bit(tipo, servico);
    if (!m || !bit) return false;
    return ((tipo == TIPO_VACINA ? m->vacinas : m->especialidades) & bit) != 0;
}

const char *uf_sigla(unsigned codigo)
{
    return codigo >= 1 && codigo <= 27 ? UFS[codigo] : "??";
}

int estado_indice_por_codigo(unsigned codigo)
{
    for (int i = 0; i < N_ESTADOS; i++)
        if ((unsigned)ESTADOS[i].codigo == codigo) return i;
    return -1;
}

int estado_indice_por_sigla(const char *sigla)
{
    for (int i = 0; i < N_ESTADOS; i++)
        if (igual_sem_caixa(ESTADOS[i].sigla, sigla)) return i;
    return -1;
}

const municipio_info *municipio_info_de(int indice_estado, int codigo)
{
    if (indice_estado < 0 || indice_estado >= N_ESTADOS) return NULL;
    const estado_info *e = &ESTADOS[indice_estado];
    for (int i = 0; i < e->n_municipios; i++)
        if (e->municipios[i].codigo == codigo) return &e->municipios[i];
    return NULL;
}
