# SUS Distribuído: distribuição e compensação de vacinas e consultas

Trabalho de **Sistemas Distribuídos** em **C**. O projeto simula uma versão simplificada do SUS em três
níveis: **Federal**, **Estadual** e **Municipal**. Qualquer cidadão pode ser atendido em qualquer município
do país, e o atendimento feito fora da cidade de origem é **compensado na cota do mês seguinte**.

```
                    ┌──────────────────────────────┐
                    │  FEDERAL (Ministério/nuvem)  │   processo federal.exe
                    └──────────────┬───────────────┘
                     Socket TCP    │    Socket TCP
              ┌────────────────────┴────────────────────┐
     ┌────────┴────────┐                       ┌────────┴────────┐
     │   ESTADO  GO    │                       │   ESTADO  MG    │   processos estado.exe
     └────────┬────────┘                       └────────┬────────┘
          RPC │ (10 municípios)                     RPC │ (10 municípios)
   ┌──────┬───┴──┬──────┐                   ┌──────┬───┴──┬──────┐
   │Goiânia│ ... │Catalão│                  │Uberlândia│ ...│Divinópolis│   processos municipio.exe
   └───┬───┘     └───────┘                  └────┬─────┘    └──────────┘
   IPC │ (Named Pipe)                         IPC │ (Named Pipe)
   ┌───┴────┐                                ┌───┴────┐
   │Cidadão │  cidadao.exe / demo            │Cidadão │
   └────────┘                                └────────┘
```

| Ligação | Mecanismo | Onde está no código |
|---|---|---|
| Estado ↔ Federal | **Socket TCP** com protocolo de mensagens próprio | `src/federal.c`, `src/estado.c`, `src/comum/net.c` |
| Município ↔ Estado | **RPC** feito no projeto (stubs, dispatcher e serialização) sobre TCP | `src/comum/rpc.c`, `src/comum/protocolo.c` |
| Cidadão ↔ Município | **IPC** com *Named Pipe* no Windows (*Unix Domain Socket* no Linux) | `src/comum/ipc.c`, `src/municipio.c` |

**Artigo técnico (normas ABNT):** [Artigo_SUS_Distribuido_ABNT.docx](Artigo_SUS_Distribuido_ABNT.docx) (Word) ·
[ARTIGO.md](ARTIGO.md) (leitura no navegador)

**Autores:** Kayo Gabriel e Gustavo Santos Dias · Sistemas Distribuídos · PUC Goiás · Prof. Claudio

---

## 1. Como instalar e rodar (Windows)

### 1.1 Compilador

O projeto usa o **GCC (MinGW-w64)**. Se ainda não tiver, abra o PowerShell e rode:

```powershell
winget install BrechtSanders.WinLibs.POSIX.UCRT
```

O `compilar.bat` encontra o GCC sozinho, mesmo que ele não esteja no PATH.

### 1.2 Compilar

Dê dois cliques em **`compilar.bat`** ou rode no terminal, dentro da pasta do projeto:

```powershell
.\compilar.bat
```

Os programas são gerados em `bin\`.

### 1.3 Rodar

| Arquivo | Para que serve |
|---|---|
| **`demo.bat`** | **Apresentação.** Sobe os 23 processos e roda todos os casos, **pausando** entre eles (ENTER para seguir). Os logs de cada processo aparecem ao vivo. |
| `demo_rapida.bat` | O mesmo roteiro, sem pausas. |
| `testar.bat` | Compila, roda os **52 testes unitários** e depois a demo completa como **teste de integração** (47 conferências). |
| `iniciar_sistema.bat` | Sobe o sistema e o deixa no ar para uso manual com `cidadao.exe` e `painel.exe` em **outra** janela. |

Com o sistema no ar (via `iniciar_sistema.bat`), em outra janela:

```powershell
.\bin\painel.exe cidadaos MG 2
```
```powershell
.\bin\cidadao.exe MG 2 13303810 241.883.380-16 vacina gripe
```
```powershell
.\bin\painel.exe virar-mes
```

Outros comandos do painel: `estoques`, `status`, `historico MG 2`, `cadastrar GO 3 "Nome" CPF` e
`decodificar <ID>`. Rodando `cidadao.exe` sem argumentos, ele abre um menu interativo.

> O cadastro inicial é **fictício** e gerado sempre igual: 5 cidadãos por município, com CPFs válidos
> pelo cálculo dos dígitos verificadores, mas inventados.

---

## 2. O que a demonstração mostra

| Passo | Situação | O que se comprova |
|---|---|---|
| 1 | Mês 1 | O Federal envia 500 vacinas e 500 consultas a cada estado, e cada município recebe 50 e 50. |
| Caso 1 | Cidadão de Araguari vacinado em Araguari | Atendimento **local**: o estoque cai para 49. |
| Caso 2 | Cidadão de Uberlândia vacinado em Araguari | **Compensação interna**: no mês 2, Uberlândia recebe 49 e Araguari 51. Os dois estados respondem **LIMPO** ao Federal. |
| Caso 3 | Cidadão de Itumbiara/GO atendido em Uberlândia/MG | **Compensação interestadual**: MG responde **COM_PENDENCIAS (1)**. No mês 3, GO recebe 499 consultas e MG 501, Itumbiara recebe 49 e Uberlândia 51. Itumbiara fica sabendo pelo ajuste que chega junto com a cota do mês 3. |
| Caso 4 | Cardiologia em Araguari, que não oferece | O Estado calcula a rota pelo **grafo (Dijkstra)**, indica Uberlândia (35 km), e o cidadão é atendido lá. |
| Caso 5 | Cadastro de um novo cidadão | O **ID de 64 bits** é gerado pelo Estado. CPF repetido é recusado. |
| Caso 5b | Goiânia gasta toda a cota de vacinas | O município **continua atendendo** acima da cota (o estoque fica negativo). No mês seguinte ele volta à cota normal. |
| Caso 6 | CPF errado ou estado fora da federação | O pedido é recusado sem gastar estoque. |
| Caso 7 | Processo de Araguari derrubado e religado | O estoque é recuperado do disco (**persistência**). |
| Caso 8 | Estado de MG derrubado durante um atendimento | O município atende mesmo assim e **guarda o aviso** (*store-and-forward*). Quando o Estado volta, o aviso é entregue e a compensação acontece. |
| Final | Mês 4 | Os números batem e o **total nacional se conserva** (1.000 vacinas e 1.000 consultas). |
| Caso 9 | Itumbiara fora do ar na virada do mês | O Estado guarda que a cota não foi entregue e **reenvia** quando o município volta. |

---

## 3. Regras do sistema

### 3.1 ID do cidadão (64 bits, padrão `ID > E > M`)

```
 63                         21 20      16 15              0
 +-----------------------------+----------+----------------+
 |   ID do cidadão (43 bits)   | UF (5 b) | Município (16) |
 +-----------------------------+----------+----------------+

 codificar:  id = (cidadao << 21) | (estado << 16) | municipio
 decodificar: cidadao = id >> 21;  estado = (id >> 16) & 0x1F;  municipio = id & 0xFFFF
```

- A UF usa a ordem alfabética das 27 siglas (GO = 9, MG = 11, SP = 26).
- Os municípios são numerados **dentro de cada estado** (GO-01, …, MG-10). Por isso o município só
  considera o cidadão "local" quando o **estado e o município** do ID batem com os dele.
- O código do IBGE (7 dígitos) não cabe em 16 bits, então não é usado.
- O ID trafega como texto decimal, o que evita o limite de 32 bits de inteiros de formatos como o XML-RPC.

### 3.2 Cotas e compensação

- A cota mensal é de **50 vacinas e 50 consultas por município**. O valor é configurável em
  `config/rede.conf`.
- O atendimento nunca é negado por o cidadão ser de fora (**acesso universal**).
- **Cidadão do mesmo estado:** o Estado faz a compensação sozinho na virada do mês, com −1 no município
  de origem e +1 em quem atendeu. O Federal não participa.
- **Cidadão de outro estado:** a pendência fica no Estado até o Federal perguntar
  (`CONSULTAR_PENDENCIAS`). O Estado responde `LIMPO`, ou `COM_PENDENCIAS` seguido dos itens. O
  Federal aplica −1 no **município exato** de origem e +1 no município que atendeu.
- Se o desconto passar da cota, o município recebe 0 e a diferença vira **dívida** para o mês
  seguinte. Nada é criado nem perdido.
- O saldo que sobra num mês **não acumula**: o lote do mês seguinte substitui o estoque.

### 3.3 Protocolo de pendências (Socket)

```
Federal                                   Estado
   | -- CONSULTAR_PENDENCIAS (mês) -------->  |
   | <-------------------------- LIMPO ------ |   (nada pendente)
                    ou
   | <---- COM_PENDENCIAS quantidade=N ------ |   (cabeçalho/token: há itens adicionais)
   | <---- PENDENCIA 1 ... PENDENCIA N ------ |
   | <---- FIM_PENDENCIAS ------------------- |
   |  (Federal grava em disco)                |
   | -- CONFIRMAR_RECEBIMENTO --------------> |   só agora o Estado apaga as pendências
   | <-------------------------- OK --------- |
```

Cada atendimento tem um identificador único (`MG-01-M2-0001`). Se uma mensagem chegar repetida
(por exemplo, num reenvio depois de uma falha), ela é ignorada. Assim nenhuma compensação é perdida e
nenhuma é aplicada duas vezes.

---

## 4. Estrutura de pastas e o que cada arquivo faz

```
sus-distribuido/
├── compilar.bat, demo.bat, demo_rapida.bat, testar.bat, iniciar_sistema.bat
├── Makefile                 compilação no Linux (make, make testes)
├── config/rede.conf         endereços, portas e cotas
├── src/
│   ├── federal.c            nível Federal: ciclo mensal e compensação interestadual
│   ├── estado.c             nível Estadual: cadastro, pendências, rotas, repasse das cotas
│   ├── municipio.c          nível Municipal: atendimento (IPC), estoque, avisos ao Estado
│   ├── cidadao.c            programa do cidadão (cliente IPC)
│   ├── painel.c             painel administrativo
│   ├── demo.c               demonstração automática e teste de integração
│   └── comum/
│       ├── plataforma.c/h   diferenças entre Windows e Linux (tempo, pastas, threads)
│       ├── net.c/h          sockets TCP e servidor com uma thread por conexão
│       ├── msg.c/h          formato das mensagens "chave=valor" e quadro com o tamanho
│       ├── rpc.c/h          RPC: stub genérico do cliente e dispatcher do servidor
│       ├── protocolo.c/h    stubs tipados (estado.*, municipio.*) e contratos do Socket
│       ├── ipc.c/h          Named Pipes (Windows) e Unix Domain Socket (Linux)
│       ├── ids.c/h          ID de 64 bits e validação de CPF
│       ├── cotas.c/h        regra de compensação (função pura e testada)
│       ├── grafo.c/h        Dijkstra para achar o município mais próximo
│       ├── dados.c/h        estados, municípios, serviços oferecidos e estradas
│       ├── config.c/h       leitura do rede.conf
│       ├── log.c/h          logs (tela e logs/*.log)
│       ├── acesso.c/h       funções usadas pelo painel, pelo cidadão e pela demo
│       └── processo.c/h     inicia e encerra processos (demo)
├── tests/testes.c           testes unitários
├── ARTIGO.md                artigo técnico (versão para leitura no GitHub)
├── Artigo_SUS_Distribuido_ABNT.docx   artigo no padrão ABNT, em Word
├── bin/  obj/               gerados pela compilação
├── dados/                   estado salvo de cada processo (gerado ao rodar)
└── logs/                    log de cada processo (gerado ao rodar)
```

---

## 5. Rodar em máquinas diferentes

Em `config/rede.conf`, troque os `host` pelos IPs reais de cada máquina e mude `escuta.host` para
`0.0.0.0`. Por exemplo, o Federal numa máquina "na nuvem" e cada Estado em outra. O IPC
(cidadão ↔ município) é sempre local, por definição.

No **Linux** o mesmo código compila sem mudanças:

```bash
make && ./bin/demo
```

---

## 6. Problemas comuns

- **"Já existe um sistema rodando na porta 5000"**: há uma demo aberta em outra janela. Feche-a. Se não houver janela aberta (a demo travou e deixou processos para trás), encerre-os com: `taskkill /F /IM federal.exe /IM estado.exe /IM municipio.exe`
- **O firewall do Windows pergunta sobre acesso à rede**: por padrão tudo escuta só em `127.0.0.1`, mas,
  se perguntar, pode permitir em rede privada.
- **`gcc` não encontrado**: instale com o comando `winget` da seção 1.1.
