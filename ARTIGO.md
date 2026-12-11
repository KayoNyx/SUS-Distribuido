# Distribuição Federalizada de Vacinas e Consultas: uma Implementação Distribuída em Três Níveis com Socket, RPC e IPC

**Kayo Gabriel** e **Gustavo Santos Dias**
Pontifícia Universidade Católica de Goiás (PUC Goiás)
Disciplina: Sistemas Distribuídos – Prof. Claudio – 08/12/2026

---

## Resumo

Este trabalho apresenta a implementação, em linguagem C, de um sistema distribuído que simula a
distribuição mensal de vacinas e consultas de um sistema público de saúde organizado em três níveis:
Federal, Estadual e Municipal. O sistema garante o acesso universal (qualquer cidadão pode ser atendido
em qualquer município) e compensa, no mês seguinte, a cota do município que prestou o atendimento,
descontando-a do município de origem do cidadão. A comunicação Estado–Federal usa sockets TCP com um
protocolo de mensagens próprio. A comunicação Município–Estado usa um mecanismo de chamada de
procedimento remoto (RPC) desenvolvido no projeto. A comunicação Cidadão–Município usa comunicação
entre processos (IPC) por *named pipes*. Cada cidadão é identificado por um inteiro de 64 bits que
codifica o identificador pessoal, o estado e o município de origem, o que permite decidir localmente,
por operações de bits, se um atendimento é local, intermunicipal ou interestadual. A solução foi validada
por 52 testes unitários e por um teste de integração com 23 processos e 47 verificações automáticas,
incluindo cenários de falha de processos. O total nacional de recursos se conservou em todos os casos.

**Palavras-chave:** sistemas distribuídos; socket; RPC; IPC; compensação de cotas; saúde pública.

---

## 1. Introdução

A distribuição de insumos de saúde num país de dimensões continentais envolve várias esferas de governo.
No Brasil, a Lei nº 8.080/1990 estabelece a universalidade do acesso ao SUS e a descentralização
político-administrativa, com direção única em cada esfera de governo (BRASIL, 1990). Na prática, o
nível federal repassa recursos aos estados, que os redistribuem aos municípios, e são os municípios que
atendem o cidadão.

Essa organização cria um problema de contabilidade distribuída. Quando um cidadão de Uberlândia se
vacina em Araguari, Araguari gasta uma dose da própria cota para atender alguém que não é seu. Negar o
atendimento violaria o princípio da universalidade. Não compensar o gasto prejudicaria, ao longo do tempo,
os municípios que mais atendem pessoas de fora, como os polos regionais.

Este trabalho propõe e implementa um sistema distribuído que resolve esse problema com três ideias:

1. cada nível é um **processo independente**, com seu próprio estado e sua própria persistência, e não
   existe um banco de dados central;
2. o atendimento **nunca é negado** por origem: o município atende e **notifica**, e a compensação
   acontece de forma **assíncrona**, na virada do mês;
3. a compensação é resolvida **no nível mais baixo possível**: o próprio Estado acerta os atendimentos
   entre seus municípios, e o Federal trata **apenas** as pendências entre estados.

O restante do artigo está organizado assim: a Seção 2 discute alternativas arquiteturais e o levantamento
de requisitos; a Seção 3 detalha as decisões de implementação; a Seção 4 apresenta uma avaliação crítica
e os trabalhos futuros.

---

## 2. Contexto e Fundamentação

### 2.1 Arquitetura centralizada versus distribuída

A solução mais simples seria um **banco de dados centralizado** em que todos os municípios registrassem
seus atendimentos. Ela tem vantagens claras: consistência forte, consultas globais triviais e
implementação simples. No entanto, apresenta problemas conhecidos de sistemas centralizados
(TANENBAUM; VAN STEEN, 2007; COULOURIS *et al.*, 2013):

- **ponto único de falha**: se o servidor central cai, nenhum município consegue atender com segurança;
- **escalabilidade**: cerca de 5.570 municípios gerando transações num único servidor;
- **latência e dependência de rede**: um atendimento local passaria a depender de um servidor distante;
- **autonomia administrativa**: o desenho não reflete a organização federativa, em que cada esfera
  administra os próprios dados.

A alternativa adotada é uma arquitetura **hierárquica e descentralizada** (municipalizada). Cada
município decide e registra localmente, cada estado mantém o cadastro dos seus cidadãos e acerta as
contas internas, e o nível federal se limita ao que só ele pode fazer: o lote mensal e o acerto entre
estados. Essa divisão reduz o tráfego que chega ao topo da hierarquia, porque os atendimentos internos
de um estado nunca chegam ao Federal, e contém falhas, porque a queda de um estado não afeta os demais.
Replicação e balanceamento de carga de cada nível foram considerados, mas ficaram fora do escopo
(Seção 2.4).

### 2.2 Mecanismos de comunicação

O enunciado pede três mecanismos de comunicação, e cada um foi usado onde se encaixa melhor:

- **Socket TCP (Estado ↔ Federal).** O Federal está conceitualmente "na nuvem", numa máquina remota. A
  troca com os estados é orientada a **mensagens** e tem um diálogo de várias etapas (consulta, cabeçalho,
  itens, confirmação), o que se modela naturalmente sobre um fluxo TCP com protocolo próprio
  (STEVENS; FENNER; RUDOFF, 2003).
- **RPC (Município ↔ Estado).** As interações entre município e estado são do tipo *requisição–resposta*
  com semântica de função ("valide este cidadão", "receba a cota do mês"). A chamada de procedimento
  remoto esconde a rede atrás de uma chamada de função (BIRRELL; NELSON, 1984). Como o RPC clássico do
  Unix (Sun RPC/`rpcgen`) não está disponível no Windows, o RPC foi implementado no projeto, com
  *stubs*, *dispatcher* e serialização próprios.
- **IPC (Cidadão ↔ Município).** O atendimento ao cidadão acontece "no balcão", na mesma máquina do
  município. Para comunicação local entre processos, o sistema operacional oferece mecanismos mais
  leves e mais restritos que a rede: *named pipes* no Windows e *Unix domain sockets* no Linux
  (TANENBAUM; BOS, 2016; MICROSOFT, [s.d.]).

### 2.3 Levantamento de requisitos

**Requisitos funcionais**

| # | Requisito |
|---|---|
| RF1 | Três níveis de processos: Federal, Estados (pelo menos 2) e Municípios (pelo menos 10 por estado). |
| RF2 | Identificação do cidadão por CPF e por um ID de 64 bits no padrão `ID > E > M` (43, 5 e 16 bits). |
| RF3 | O cadastro e a identificação do cidadão ficam no estado de origem. |
| RF4 | Dois tipos de evento: vacina (contra qual doença) e consulta (qual especialidade). |
| RF5 | Cota mensal de 50 vacinas e 50 consultas por município. |
| RF6 | Acesso universal: o município atende cidadãos de qualquer lugar. |
| RF7 | Compensação interna (mesmo estado) feita pelo próprio estado, sem o Federal. |
| RF8 | Compensação interestadual feita pelo Federal, que consulta as pendências dos estados (resposta "limpa" ou "com pendências") e informa o município exato a ser descontado. |
| RF9 | O estado e o município de origem do cidadão são notificados quando ele é atendido fora. |
| RF10 | Se o município não tiver o serviço, indica-se outro município que o tenha e entrega-se uma "chave" de encaminhamento. |

**Requisitos não funcionais**

| # | Requisito |
|---|---|
| RNF1 | Comunicação Estado ↔ Federal por socket. Uso de RPC e IPC nos demais níveis. |
| RNF2 | Nenhuma compensação pode ser perdida ou aplicada duas vezes, mesmo com falhas de processos. |
| RNF3 | Cada processo mantém seu estado em disco e se recupera após reinício. |
| RNF4 | Executável no Windows, portátil para Linux, sem bibliotecas externas. |
| RNF5 | Execução observável: os logs mostram por qual mecanismo cada mensagem trafega. |

### 2.4 Definição de escopo

**Dentro do escopo:** todos os requisitos acima, uma demonstração automatizada com verificação dos
resultados, ferramentas de linha de comando para uso manual e testes automatizados.

**Fora do escopo (decisões conscientes):**

- **Camada completa de rotas com grafos.** O roteamento entre municípios foi tratado como opcional. O
  sistema usa um grafo simples por estado (Dijkstra) apenas para indicar o município mais próximo com o
  serviço. Roteamento entre estados e otimização de deslocamentos ficaram como trabalho futuro.
- **Interface gráfica.** Opcional no enunciado. A interface é por terminal, com logs coloridos.
- **Segurança.** Não há autenticação entre processos nem criptografia do tráfego.
- **Replicação e consenso.** Não há réplicas dos nós Federal e Estadual nem eleição de líder.
- **Dados reais.** Cadastros, distâncias e serviços oferecidos são fictícios ou aproximados.

---

## 3. Definições de Implementação

### 3.1 Arquitetura

O sistema é composto por **23 processos**: 1 Federal, 2 Estados (Goiás e Minas Gerais) e 20 Municípios
(10 por estado). Todos são programas em C compilados a partir do mesmo código-fonte (C11, GCC). Cada
processo atende várias conexões ao mesmo tempo, com **uma thread por conexão** (POSIX threads), e
protege os próprios dados com *mutex*.

```
Federal  <== Socket TCP ==>  Estado (GO, MG)  <== RPC ==>  Município (x10)  <== IPC ==>  Cidadão
```

As camadas de rede ficam isoladas num módulo de plataforma. Assim, o mesmo código usa Winsock e
*named pipes* no Windows, e *BSD sockets* e *Unix domain sockets* no Linux.

### 3.2 Formato das mensagens

Todas as mensagens (nos três mecanismos) usam o mesmo formato textual de pares `chave=valor`, um por
linha. Listas são representadas por chaves indexadas (`aj.0.municipio`, `aj.1.municipio`, …). Para
transmissão, cada mensagem vai num **quadro**: 4 bytes com o tamanho, em *big-endian*, seguidos do
conteúdo. Esse enquadramento resolve um problema clássico do TCP, que é um fluxo de bytes sem
fronteiras: o receptor sabe exatamente onde cada mensagem termina, mesmo que os bytes cheguem
fragmentados ou concatenados.

O formato textual tem duas vantagens: as mensagens são legíveis nos logs, o que ajuda na depuração e na
apresentação, e inteiros de 64 bits trafegam sem perda. Num formato como o XML-RPC, cujo tipo inteiro é
de 32 bits, o ID do cidadão não caberia.

### 3.3 Identificador de 64 bits

O ID é montado e desmontado apenas com deslocamentos e máscaras:

```
id        = (cidadao << 21) | (estado << 16) | municipio
cidadao   =  id >> 21                      (43 bits)
estado    = (id >> 16) & 0x1F              (5 bits: até 32 UFs)
municipio =  id & 0xFFFF                   (16 bits: até 65.536 municípios)
```

Uma decisão importante foi numerar os municípios **dentro de cada estado** (GO-01…GO-10,
MG-01…MG-10), já que o código do IBGE, com 7 dígitos, não cabe em 16 bits. Com essa numeração, o teste
"o cidadão é deste município" precisa comparar o par **(estado, município)**. Comparar só o município
classificaria erroneamente um cidadão de SP-05 como local em MG-05. Esse ponto é coberto por teste
unitário.

Ao receber um pedido, o município decodifica o ID e decide sozinho, sem nenhuma comunicação, se o
cidadão é local. A **validação** do cadastro, porém, é feita no estado de origem. Se o cidadão é de outro
estado, o pedido percorre Município → Estado (RPC) → Federal (Socket) → Estado de origem (Socket), e a
resposta faz o caminho inverso.

### 3.4 RPC implementado no projeto

O RPC segue o modelo clássico de Birrell e Nelson (1984):

- **Stub do cliente** (`stub_estado_validar_cidadao`, `stub_municipio_receber_cota`, …): recebe
  argumentos tipados, empacota o nome do procedimento e os argumentos numa mensagem (*marshalling*),
  envia, espera a resposta e a desempacota.
- **Dispatcher do servidor:** cada processo registra uma tabela `{nome, função}`. Ao receber uma
  chamada, o dispatcher localiza o procedimento, executa a função e devolve `rpc.status=OK` ou `ERRO`
  com a descrição.
- **Semântica de falha:** o cliente distingue **falha de rede** (servidor inalcançável) de **erro
  remoto** (o servidor respondeu com erro). Essa distinção importa: na primeira, a notificação é
  guardada para reenvio; na segunda, não adianta reenviar.

Procedimentos do Estado: `validar_cidadao`, `notificar_atendimento`, `indicar_municipio`,
`consumir_chave`, `listar_cidadaos`, `cadastrar_cidadao`, `status`. Procedimentos do Município:
`receber_cota`, `registrar_historico`, `consultar_estoque`.

### 3.5 Protocolo de pendências (Socket)

Na virada do mês, o Federal executa, para cada estado:

1. `CONSULTAR_PENDENCIAS` → o Estado responde `LIMPO` ou `COM_PENDENCIAS quantidade=N`. Esse cabeçalho
   funciona como o *token* inicial que avisa que há itens adicionais a buscar;
2. em seguida chegam `N` mensagens `PENDENCIA` (evento, cidadão, tipo, município de origem e município
   que atendeu) e `FIM_PENDENCIAS`;
3. o Federal **grava as pendências em disco** e só então envia `CONFIRMAR_RECEBIMENTO`;
4. só depois da confirmação o Estado apaga as pendências.

Com esse esquema de confirmação, a perda de conexão em qualquer ponto não perde dados: se a confirmação
não chega, as pendências continuam no Estado e são enviadas no ciclo seguinte. O risco oposto, de
duplicação, é eliminado porque cada atendimento tem um **identificador único de evento**
(`MG-01-M2-0001`) e tanto o Estado quanto o Federal ignoram eventos já processados. A combinação de
entrega **pelo menos uma vez** com **idempotência** produz, na prática, o efeito de processamento
**exatamente uma vez** (TANENBAUM; VAN STEEN, 2007).

Por fim, o Federal envia `DISTRIBUIR_COTAS` a cada estado com o lote do mês
(`50 × nº de municípios ± ajustes`) e a lista de ajustes. Cada ajuste indica **o município exato**, o
tipo, o valor (±1) e o motivo.

### 3.6 Algoritmo de compensação

A regra é uma função pura (`cotas_calcular`), sem rede, o que permite testá-la isoladamente:

```
para cada município m:  valor[m] = base - divida_anterior[m]
para cada ajuste (m, tipo, delta):  valor[m][tipo] += delta
se valor < 0:  cota = 0 e divida = -valor     senão:  cota = valor e divida = 0
```

O Estado monta os ajustes de duas fontes: as **pendências internas**, que ele próprio registrou (−1 na
origem e +1 em quem atendeu), e os **ajustes interestaduais** recebidos do Federal. Como todo −1 tem
um +1 correspondente, a soma de cotas e dívidas do país é **invariante**. Essa propriedade é verificada
automaticamente ao final de cada ciclo da demonstração.

### 3.7 Notificações e tolerância a falhas

Quando atende alguém de fora, o município coloca a notificação numa **fila persistente** e tenta
entregá-la ao Estado. Se o Estado estiver fora do ar, o município **atende mesmo assim** (acesso
universal), registra o aviso no disco e uma thread de reenvio tenta de novo a cada 3 segundos
(*store-and-forward*). O Estado, por sua vez, avisa o município de origem do cidadão, diretamente via
RPC se for do mesmo estado ou via Federal se for de outro.

Cada processo grava o próprio estado em disco a cada alteração, de forma atômica: escreve um arquivo
temporário e o renomeia. Um processo derrubado e reiniciado retoma do ponto em que parou.

### 3.8 Encaminhamento por grafo e chave

Cada estado tem um grafo não direcionado em que os municípios são vértices e as estradas, arestas
ponderadas pela distância aproximada em km. Quando um município não oferece um serviço (por exemplo,
cardiologia em Araguari) ou está sem estoque, o Estado executa **Dijkstra** (DIJKSTRA, 1959) a partir
dele. Em seguida, percorre os candidatos que oferecem o serviço em ordem de distância, consulta o estoque
de cada um por RPC e escolhe o primeiro disponível. O cidadão recebe a rota e uma **chave de
encaminhamento** de uso único, que o município de destino valida com o Estado.

### 3.9 Validação

| Verificação | Resultado |
|---|---|
| Testes unitários (ID de 64 bits, CPF, mensagens, compensação, grafo, Socket, RPC, IPC) | 52/52 |
| Teste de integração (23 processos, 8 cenários, 4 meses simulados) | 47/47 |

Resultados observados na demonstração:

| Cenário | Mês seguinte |
|---|---|
| Cidadão de Uberlândia vacinado em Araguari (MG→MG) | Uberlândia 49, Araguari 51 vacinas; ambos os estados respondem LIMPO |
| Cidadão de Itumbiara/GO atendido em Uberlândia/MG | MG responde COM_PENDENCIAS (1); lote GO = 499 e MG = 501 consultas; Itumbiara 49, Uberlândia 51 |
| Cardiologia pedida em Araguari | Encaminhado a Uberlândia (35 km) com chave; no mês seguinte, Araguari 49, Uberlândia 51 consultas |
| Município reiniciado | Estoque recuperado do disco |
| Estado fora do ar durante um atendimento | Atendimento realizado; aviso entregue quando o Estado volta; compensação aplicada |
| Total nacional ao fim de cada mês | 1.000 vacinas e 1.000 consultas (conservado) |

---

## 4. Conclusão

O sistema cumpre os requisitos propostos. Os três níveis são processos independentes, que se comunicam
pelos três mecanismos pedidos, cada um no ponto em que faz mais sentido. O acesso universal é garantido
e a compensação, interna ou interestadual, chega ao município exato. Os pontos mais fortes da solução
são:

- **a compensação no nível mais baixo possível**, que mantém o Federal fora dos acertos internos e
  reduz o tráfego no topo da hierarquia;
- **a robustez do protocolo de pendências**: confirmação após gravar em disco, mais identificadores
  únicos de evento, de modo que nenhuma compensação se perde nem se duplica;
- **a continuidade do atendimento com falhas**: o município atende e guarda o aviso mesmo com o Estado
  fora do ar;
- **a verificabilidade**: a regra de compensação é uma função pura testada e a demonstração confere
  automaticamente os números e a conservação do total nacional.

**Limitações.** É preciso reconhecer que:

1. O **Federal é um ponto único de falha** para o acerto interestadual. Enquanto ele está fora do ar,
   nada se perde (as pendências ficam nos estados), mas o ciclo mensal não acontece.
2. Com o Estado fora do ar, o município atende **sem validar o cadastro**. É uma troca consciente entre
   disponibilidade e segurança, que um sistema real precisaria auditar depois.
3. **Não há segurança**: as mensagens não são autenticadas nem criptografadas, e qualquer processo da
   rede poderia se passar por um estado.
4. A **filiação é estática**: endereços e municípios vêm de configuração, sem descoberta dinâmica.
5. A **virada do mês é comandada manualmente** pelo painel, sem relógio sincronizado. Um atendimento
   que chega durante a coleta de pendências entra no ciclo seguinte, o que é correto, mas não é
   anunciado ao usuário.
6. Os dados são **fictícios** e a escala é pequena (2 estados e 20 municípios). Não foram feitos testes
   de carga.

**Trabalhos futuros.** Replicar o nível Federal, por exemplo com replicação primário–backup ou consenso
(Raft), para eliminar o ponto único de falha; autenticar processos com TLS e certificados; ampliar o
grafo para rotas entre estados e considerar o estoque na escolha da rota, completando a camada de
roteamento que ficou como opcional; automatizar o ciclo mensal com relógio lógico ou agendamento;
substituir a persistência em arquivos por um armazenamento transacional local em cada nó; e criar uma
interface gráfica de acompanhamento.

---

## Referências

BIRRELL, A. D.; NELSON, B. J. Implementing remote procedure calls. **ACM Transactions on Computer
Systems**, v. 2, n. 1, p. 39–59, 1984.

BRASIL. Lei nº 8.080, de 19 de setembro de 1990. Dispõe sobre as condições para a promoção, proteção e
recuperação da saúde, a organização e o funcionamento dos serviços correspondentes e dá outras
providências. **Diário Oficial da União**, Brasília, DF, 20 set. 1990.

COULOURIS, G.; DOLLIMORE, J.; KINDBERG, T.; BLAIR, G. **Sistemas distribuídos: conceitos e projeto**.
5. ed. Porto Alegre: Bookman, 2013.

DIJKSTRA, E. W. A note on two problems in connexion with graphs. **Numerische Mathematik**, v. 1,
p. 269–271, 1959.

MICROSOFT. **Named Pipes**. Microsoft Learn – Win32 apps, [s.d.]. Disponível em:
https://learn.microsoft.com/windows/win32/ipc/named-pipes. Acesso em: 8 dez. 2026.

STEVENS, W. R.; FENNER, B.; RUDOFF, A. M. **UNIX network programming, volume 1: the sockets networking
API**. 3. ed. Boston: Addison-Wesley, 2003.

TANENBAUM, A. S.; BOS, H. **Sistemas operacionais modernos**. 4. ed. São Paulo: Pearson, 2016.

TANENBAUM, A. S.; VAN STEEN, M. **Sistemas distribuídos: princípios e paradigmas**. 2. ed. São Paulo:
Pearson Prentice Hall, 2007.
