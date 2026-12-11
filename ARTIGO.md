# DISTRIBUIÇÃO FEDERALIZADA DE VACINAS E CONSULTAS: UMA IMPLEMENTAÇÃO DISTRIBUÍDA EM TRÊS NÍVEIS COM SOCKET, RPC E IPC

*Federalized distribution of vaccines and medical appointments: a three-level distributed implementation with Sockets, RPC and IPC*

<p align="right">Kayo Gabriel¹<br>Gustavo Santos Dias²</p>

> **Versão formatada (ABNT, Word):** [Artigo_SUS_Distribuido_ABNT.docx](Artigo_SUS_Distribuido_ABNT.docx)

---

**Resumo:** Este trabalho apresenta a implementação, em linguagem C, de um sistema distribuído que simula a distribuição mensal de vacinas e consultas de um sistema público de saúde organizado em três níveis: Federal, Estadual e Municipal. O sistema garante o acesso universal, de modo que qualquer cidadão pode ser atendido em qualquer município, e compensa no mês seguinte a cota do município que prestou o atendimento, descontando-a do município de origem do cidadão. A comunicação entre Estado e Federal utiliza sockets TCP com um protocolo de mensagens próprio; a comunicação entre Município e Estado utiliza um mecanismo de chamada de procedimento remoto (RPC) desenvolvido no projeto; e a comunicação entre Cidadão e Município utiliza comunicação entre processos (IPC) por meio de *named pipes*. Cada cidadão é identificado por um inteiro de 64 bits que codifica o identificador pessoal, o estado e o município de origem, o que permite decidir localmente, por operações bit a bit, se um atendimento é local, intermunicipal ou interestadual. A solução foi validada por 52 testes unitários e por um teste de integração com 23 processos e 47 verificações automáticas, incluindo cenários de falha de processos, com conservação do total nacional de recursos em todos os casos.

**Palavras-chave:** sistemas distribuídos; socket; chamada de procedimento remoto; comunicação entre processos; saúde pública.

***Abstract*:** *This work presents the implementation, in the C language, of a distributed system that simulates the monthly distribution of vaccines and medical appointments in a public health system organized in three levels: Federal, State and Municipal. The system guarantees universal access, so that any citizen can be served in any municipality, and in the following month it compensates the quota of the municipality that provided the service, deducting it from the citizen's municipality of origin. Communication between State and Federal levels uses TCP sockets with a custom message protocol; communication between Municipality and State uses a remote procedure call (RPC) mechanism developed in the project; and communication between Citizen and Municipality uses inter-process communication (IPC) through named pipes. Each citizen is identified by a 64-bit integer that encodes the personal identifier, the state and the municipality of origin, which allows deciding locally, through bitwise operations, whether a service is local, intermunicipal or interstate. The solution was validated by 52 unit tests and by an integration test with 23 processes and 47 automatic checks, including process failure scenarios, with the national total of resources preserved in every case.*

***Keywords*:** *distributed systems; socket; remote procedure call; inter-process communication; public health.*

---

## 1 INTRODUÇÃO

A distribuição de insumos de saúde em um país de dimensões continentais envolve diferentes esferas de governo. No Brasil, a Lei nº 8.080/1990 estabelece a universalidade do acesso ao Sistema Único de Saúde (SUS) e a descentralização político-administrativa, com direção única em cada esfera de governo (Brasil, 1990). Na prática, o nível federal repassa recursos aos estados, que os redistribuem aos municípios, e são os municípios que atendem diretamente o cidadão.

Essa organização cria um problema de contabilidade distribuída. Quando um cidadão de Uberlândia se vacina em Araguari, Araguari consome uma dose da própria cota para atender alguém que não pertence ao município. Negar o atendimento violaria o princípio da universalidade; não compensar o gasto prejudicaria, ao longo do tempo, os municípios que mais atendem pessoas de fora, como os polos regionais.

Este trabalho propõe e implementa um sistema distribuído que resolve esse problema com base em três ideias: (a) cada nível é um processo independente, com estado e persistência próprios, sem banco de dados central; (b) o atendimento nunca é negado em razão da origem do cidadão, pois o município atende e notifica, e a compensação ocorre de forma assíncrona, na virada do mês; e (c) a compensação é resolvida no nível mais baixo possível, ou seja, o próprio Estado acerta os atendimentos entre seus municípios e o nível Federal trata apenas as pendências entre estados.

O restante do artigo está organizado da seguinte forma: a seção 2 discute alternativas arquiteturais e o levantamento de requisitos; a seção 3 detalha as decisões de implementação; e a seção 4 apresenta uma avaliação crítica da solução e os trabalhos futuros.

## 2 CONTEXTO E FUNDAMENTAÇÃO

### 2.1 Arquitetura centralizada versus distribuída

A solução mais simples seria um banco de dados centralizado no qual todos os municípios registrassem seus atendimentos. Essa alternativa oferece consistência forte, consultas globais triviais e implementação simples. No entanto, apresenta problemas conhecidos dos sistemas centralizados (Tanenbaum; Van Steen, 2007; Coulouris et al., 2013): constitui um ponto único de falha, pois a queda do servidor central impediria todos os municípios de atender com segurança; tem escalabilidade limitada, diante de cerca de 5.570 municípios gerando transações em um único servidor; torna o atendimento local dependente da rede e de um servidor distante; e não reflete a organização federativa, na qual cada esfera administra seus próprios dados.

A alternativa adotada é uma arquitetura hierárquica e descentralizada. Cada município decide e registra localmente; cada estado mantém o cadastro dos seus cidadãos e acerta as contas internas; e o nível federal limita-se ao que somente ele pode realizar, isto é, o lote mensal e o acerto entre estados. Essa divisão reduz o tráfego no topo da hierarquia, já que os atendimentos internos de um estado nunca chegam ao Federal, e contém falhas, pois a indisponibilidade de um estado não afeta os demais. A replicação e o balanceamento de carga de cada nível foram considerados, mas ficaram fora do escopo, conforme a seção 2.4.

### 2.2 Mecanismos de comunicação

O enunciado do trabalho exige três mecanismos de comunicação, e cada um foi empregado onde melhor se ajusta à natureza da interação, conforme o Quadro 1.

<p align="center">Quadro 1 – Mecanismos de comunicação adotados</p>

| Ligação | Mecanismo | Justificativa |
|---|---|---|
| Estado ↔ Federal | Socket TCP | O Federal está conceitualmente em uma máquina remota, e a troca é orientada a mensagens, com um diálogo de várias etapas (consulta, cabeçalho, itens e confirmação). |
| Município ↔ Estado | RPC | As interações são do tipo requisição–resposta com semântica de função, como validar um cidadão ou receber a cota do mês. |
| Cidadão ↔ Município | IPC (*named pipe*) | O atendimento ocorre na mesma máquina do município, para a qual o sistema operacional oferece mecanismos locais mais leves e restritos que a rede. |

<p align="center"><sub>Fonte: elaborado pelos autores (2026).</sub></p>

A comunicação por socket TCP fornece um canal confiável e ordenado de bytes entre processos, sobre o qual se define o protocolo de aplicação (Stevens; Fenner; Rudoff, 2003). A chamada de procedimento remoto oculta a rede por trás de uma chamada de função (Birrell; Nelson, 1984). Como o RPC clássico do Unix (Sun RPC, com a ferramenta *rpcgen*) não está disponível no Windows, o mecanismo foi implementado no próprio projeto, com *stubs*, despachante (*dispatcher*) e serialização próprios. Para a comunicação local entre processos, foram utilizados *named pipes* no Windows e *Unix domain sockets* no Linux (Tanenbaum; Bos, 2016; Microsoft, [20--]).

### 2.3 Levantamento de requisitos

Os requisitos funcionais e não funcionais levantados a partir do enunciado e das orientações em sala estão apresentados nos Quadros 2 e 3.

<p align="center">Quadro 2 – Requisitos funcionais</p>

| Código | Requisito |
|---|---|
| RF1 | Três níveis de processos: Federal, Estados (pelo menos dois) e Municípios (pelo menos dez por estado). |
| RF2 | Identificação do cidadão por CPF e por um ID de 64 bits no padrão ID > E > M (43, 5 e 16 bits). |
| RF3 | Cadastro e identificação do cidadão mantidos no estado de origem. |
| RF4 | Dois tipos de evento: vacina (contra qual doença) e consulta (qual especialidade). |
| RF5 | Cota mensal de 50 vacinas e 50 consultas por município. |
| RF6 | Acesso universal: o município atende cidadãos de qualquer localidade. |
| RF7 | Compensação interna (mesmo estado) realizada pelo próprio estado, sem o Federal. |
| RF8 | Compensação interestadual realizada pelo Federal, que consulta as pendências dos estados (resposta "limpa" ou "com pendências") e informa o município exato a ser descontado. |
| RF9 | Notificação do estado e do município de origem quando o cidadão é atendido fora. |
| RF10 | Indicação de outro município que ofereça o serviço, com uma chave de encaminhamento, quando o município não o possui. |

<p align="center"><sub>Fonte: elaborado pelos autores (2026).</sub></p>

<p align="center">Quadro 3 – Requisitos não funcionais</p>

| Código | Requisito |
|---|---|
| RNF1 | Comunicação Estado ↔ Federal por socket; uso de RPC e IPC nos demais níveis. |
| RNF2 | Nenhuma compensação pode ser perdida ou aplicada duas vezes, mesmo diante de falhas de processos. |
| RNF3 | Cada processo mantém seu estado em disco e se recupera após reinício. |
| RNF4 | Execução no Windows, portabilidade para Linux e ausência de bibliotecas externas. |
| RNF5 | Execução observável: os registros (*logs*) indicam por qual mecanismo cada mensagem trafega. |

<p align="center"><sub>Fonte: elaborado pelos autores (2026).</sub></p>

### 2.4 Definição de escopo

Ficaram dentro do escopo todos os requisitos acima, uma demonstração automatizada com verificação dos resultados, ferramentas de linha de comando para uso manual e testes automatizados. Por decisão consciente, ficaram fora do escopo: (a) uma camada completa de rotas com grafos, tratada como opcional, de modo que o sistema utiliza apenas um grafo por estado para indicar o município mais próximo com o serviço; (b) interface gráfica, também opcional, substituída por interface em terminal com registros coloridos; (c) mecanismos de segurança, como autenticação entre processos e criptografia do tráfego; (d) replicação e consenso entre réplicas; e (e) dados reais, uma vez que cadastros, distâncias e serviços oferecidos são fictícios ou aproximados.

## 3 DEFINIÇÕES DE IMPLEMENTAÇÃO

### 3.1 Arquitetura

O sistema é composto por 23 processos: um Federal, dois Estados (Goiás e Minas Gerais) e vinte Municípios, dez por estado, conforme a Figura 1. Todos são programas em linguagem C (padrão C11), compilados a partir do mesmo código-fonte com o compilador GCC. Cada processo atende várias conexões simultaneamente, com uma *thread* por conexão (POSIX *threads*), e protege seus dados com exclusão mútua (*mutex*). As diferenças entre sistemas operacionais ficam isoladas em um módulo de plataforma, de modo que o mesmo código utiliza Winsock e *named pipes* no Windows, e *BSD sockets* e *Unix domain sockets* no Linux.

<p align="center">Figura 1 – Arquitetura do sistema em três níveis</p>

```
FEDERAL – Ministério da Saúde              (1 processo)
    |  Socket TCP
ESTADOS – Goiás e Minas Gerais            (2 processos)
    |  RPC
MUNICÍPIOS – 10 por estado                (20 processos)
    |  IPC (named pipe)
CIDADÃO – programa cliente
```

<p align="center"><sub>Fonte: elaborado pelos autores (2026).</sub></p>

### 3.2 Formato das mensagens

Todas as mensagens, nos três mecanismos, utilizam o mesmo formato textual de pares chave=valor, um por linha; listas são representadas por chaves indexadas, como *aj.0.municipio* e *aj.1.municipio*. Para a transmissão, cada mensagem é precedida por um quadro de quatro bytes com o seu tamanho, em ordem *big-endian*. Esse enquadramento resolve um problema clássico do TCP, que é um fluxo de bytes sem fronteiras entre mensagens: o receptor sabe exatamente onde cada mensagem termina, mesmo que os bytes cheguem fragmentados ou concatenados. O formato textual torna as mensagens legíveis nos registros e permite que inteiros de 64 bits trafeguem sem perda, o que não ocorreria em formatos cujo tipo inteiro é limitado a 32 bits, como o XML-RPC.

### 3.3 Identificador de 64 bits

O identificador do cidadão é montado e desmontado exclusivamente com deslocamentos e máscaras de bits, conforme a Figura 2. Os cinco bits do estado permitem 32 valores, suficientes para as 27 unidades da federação, e os dezesseis bits do município permitem 65.536 valores, suficientes para os cerca de 5.570 municípios brasileiros.

<p align="center">Figura 2 – Codificação do identificador de 64 bits (padrão ID > E > M)</p>

```
bits:  63 ............ 21 | 20 .. 16 | 15 ........ 0
       cidadão (43 bits)   | UF (5)   | município (16)

codificar:   id = (cidadao << 21) | (estado << 16) | municipio
decodificar: cidadao   =  id >> 21
             estado    = (id >> 16) & 0x1F
             municipio =  id & 0xFFFF
```

<p align="center"><sub>Fonte: elaborado pelos autores (2026).</sub></p>

Uma decisão relevante foi numerar os municípios dentro de cada estado (GO-01 a GO-10 e MG-01 a MG-10), uma vez que o código do IBGE, com sete dígitos, não cabe em dezesseis bits. Com essa numeração, a verificação de que o cidadão pertence ao município precisa comparar o par (estado, município): comparar apenas o município classificaria erroneamente um cidadão de SP-05 como local em MG-05. Ao receber um pedido, o município decodifica o ID e decide sozinho, sem nenhuma comunicação, se o cidadão é local. A validação do cadastro, porém, é realizada no estado de origem; quando o cidadão é de outro estado, o pedido percorre o caminho Município → Estado (RPC) → Federal (socket) → Estado de origem (socket), e a resposta faz o caminho inverso.

### 3.4 Chamada de procedimento remoto

O RPC desenvolvido segue o modelo clássico de Birrell e Nelson (1984). No lado cliente, os *stubs* recebem argumentos tipados, empacotam o nome do procedimento e os argumentos em uma mensagem (*marshalling*), enviam-na, aguardam a resposta e a desempacotam. No lado servidor, cada processo registra uma tabela que associa nomes de procedimentos a funções; ao receber uma chamada, o despachante localiza o procedimento, executa a função e devolve o resultado com a indicação de sucesso ou erro. O cliente distingue falha de rede, quando o servidor está inalcançável, de erro remoto, quando o servidor respondeu com erro. Essa distinção é importante porque, no primeiro caso, a notificação é guardada para reenvio e, no segundo, reenviar não teria efeito. Os procedimentos do Estado são *validar_cidadao*, *notificar_atendimento*, *indicar_municipio*, *consumir_chave*, *listar_cidadaos*, *cadastrar_cidadao* e *status*; os do Município são *receber_cota*, *registrar_historico* e *consultar_estoque*.

### 3.5 Protocolo de pendências

Na virada do mês, o Federal executa com cada estado o diálogo apresentado na Figura 3. O estado responde LIMPO, quando não há pendências interestaduais, ou COM_PENDENCIAS acompanhado da quantidade, cabeçalho que funciona como o sinal inicial de que há itens adicionais a buscar; em seguida, envia cada pendência e uma mensagem de fim de lista.

<p align="center">Figura 3 – Diálogo do protocolo de pendências entre Federal e Estado</p>

```
Federal -> Estado : CONSULTAR_PENDENCIAS (mês)
Estado  -> Federal: LIMPO                       (nada pendente)
              ou
Estado  -> Federal: COM_PENDENCIAS quantidade=N
Estado  -> Federal: PENDENCIA 1 ... PENDENCIA N
Estado  -> Federal: FIM_PENDENCIAS
         (Federal grava as pendências em disco)
Federal -> Estado : CONFIRMAR_RECEBIMENTO
         (somente agora o Estado apaga as pendências)
```

<p align="center"><sub>Fonte: elaborado pelos autores (2026).</sub></p>

Como o Federal só confirma o recebimento depois de gravar as pendências em disco, e o Estado só as apaga depois da confirmação, a perda de conexão em qualquer ponto não perde dados: sem confirmação, as pendências permanecem no Estado e são enviadas no ciclo seguinte. O risco oposto, de duplicação, é eliminado porque cada atendimento possui um identificador único de evento, como MG-01-M2-0001, e tanto o Estado quanto o Federal ignoram eventos já processados. A combinação de entrega "pelo menos uma vez" com idempotência produz, na prática, o efeito de processamento "exatamente uma vez" (Tanenbaum; Van Steen, 2007). Por fim, o Federal envia a cada estado o lote do mês, igual a 50 vezes o número de municípios mais ou menos os ajustes, com a lista de ajustes, cada um indicando o município exato, o tipo de recurso, o valor e o motivo.

### 3.6 Algoritmo de compensação

A regra de compensação foi implementada como uma função pura, sem acesso à rede, o que permitiu testá-la isoladamente. O pseudocódigo é apresentado na Figura 4.

<p align="center">Figura 4 – Pseudocódigo do cálculo de cotas com compensação</p>

```
para cada município m:
    valor[m] = base - divida_anterior[m]
para cada ajuste (m, tipo, delta):
    valor[m][tipo] = valor[m][tipo] + delta
se valor < 0:  cota = 0;  divida = -valor
senão:         cota = valor;  divida = 0
```

<p align="center"><sub>Fonte: elaborado pelos autores (2026).</sub></p>

O Estado monta os ajustes a partir de duas fontes: as pendências internas que ele próprio registrou (−1 no município de origem e +1 no município que atendeu) e os ajustes interestaduais recebidos do Federal. Como cada desconto tem um crédito correspondente, a soma de cotas e dívidas do país é invariante, propriedade verificada automaticamente ao final de cada ciclo da demonstração. Adotou-se como premissa que a cota é mensal e não acumula: o lote do mês seguinte substitui o estoque.

### 3.7 Notificações e tolerância a falhas

Ao atender um cidadão de fora, o município coloca a notificação em uma fila persistente e tenta entregá-la ao Estado. Se o Estado estiver indisponível, o município atende mesmo assim, preservando o acesso universal, registra o aviso em disco, e uma *thread* de reenvio tenta novamente a cada três segundos, no padrão *store-and-forward*. O Estado, por sua vez, avisa o município de origem do cidadão, diretamente por RPC quando ele é do mesmo estado, ou por meio do Federal quando é de outro. Cada processo grava seu estado em disco a cada alteração, de forma atômica, escrevendo um arquivo temporário e renomeando-o em seguida; assim, um processo interrompido e reiniciado retoma exatamente do ponto em que parou.

### 3.8 Encaminhamento por grafo

Cada estado mantém um grafo não direcionado cujos vértices são os municípios e cujas arestas são as estradas, ponderadas pela distância aproximada em quilômetros. Quando um município não oferece um serviço, por exemplo cardiologia em Araguari, ou está sem estoque, o Estado executa o algoritmo de Dijkstra (1959) a partir dele, percorre os candidatos que oferecem o serviço em ordem de distância, consulta por RPC o estoque de cada um e escolhe o primeiro disponível. O cidadão recebe a rota e uma chave de encaminhamento de uso único, que o município de destino valida junto ao Estado.

### 3.9 Validação

A solução foi verificada por testes unitários e por um teste de integração que executa os 23 processos, conforme a Tabela 1. Os resultados observados nos cenários da demonstração estão sintetizados no Quadro 4.

<p align="center">Tabela 1 – Verificações automatizadas</p>

| Conjunto de verificações | Aprovadas |
|---|:---:|
| Testes unitários (ID de 64 bits, CPF, mensagens, compensação, grafo, socket, RPC e IPC) | 52 de 52 |
| Teste de integração (23 processos, 8 cenários, 4 meses simulados) | 47 de 47 |

<p align="center"><sub>Fonte: elaborado pelos autores (2026).</sub></p>

<p align="center">Quadro 4 – Resultados observados na demonstração</p>

| Cenário | Resultado no mês seguinte |
|---|---|
| Cidadão de Uberlândia vacinado em Araguari (MG → MG) | Uberlândia recebe 49 e Araguari 51 vacinas; ambos os estados respondem LIMPO. |
| Cidadão de Itumbiara/GO atendido em Uberlândia/MG | MG responde COM_PENDENCIAS (1); lote de GO = 499 e de MG = 501 consultas; Itumbiara recebe 49 e Uberlândia 51. |
| Cardiologia solicitada em Araguari | Encaminhamento a Uberlândia (35 km) com chave; no mês seguinte, Araguari recebe 49 e Uberlândia 51 consultas. |
| Município reiniciado | Estoque recuperado do disco. |
| Estado indisponível durante um atendimento | Atendimento realizado; aviso entregue quando o Estado retorna; compensação aplicada. |
| Total nacional ao fim de cada mês | 1.000 vacinas e 1.000 consultas (conservado). |

<p align="center"><sub>Fonte: elaborado pelos autores (2026).</sub></p>

## 4 CONCLUSÃO

O sistema cumpre os requisitos propostos. Os três níveis são processos independentes, que se comunicam pelos três mecanismos exigidos, cada um no ponto em que faz mais sentido; o acesso universal é garantido; e a compensação, interna ou interestadual, chega ao município exato. Destacam-se como pontos fortes: a compensação no nível mais baixo possível, que mantém o Federal fora dos acertos internos e reduz o tráfego no topo da hierarquia; a robustez do protocolo de pendências, que, com confirmação após gravação em disco e identificadores únicos de evento, impede que compensações se percam ou se dupliquem; a continuidade do atendimento diante de falhas, uma vez que o município atende e guarda o aviso mesmo com o Estado indisponível; e a verificabilidade, já que a regra de compensação é uma função pura testada e a demonstração confere automaticamente os números e a conservação do total nacional.

Reconhecem-se, contudo, limitações. O Federal é um ponto único de falha para o acerto interestadual: enquanto está indisponível, nada se perde, pois as pendências permanecem nos estados, mas o ciclo mensal não ocorre. Com o Estado indisponível, o município atende sem validar o cadastro, em uma troca consciente entre disponibilidade e segurança que um sistema real precisaria auditar posteriormente. Não há autenticação nem criptografia das mensagens. A filiação dos processos é estática, definida em arquivo de configuração, e a virada do mês é comandada manualmente, sem relógio sincronizado. Por fim, os dados são fictícios e a escala é reduzida, com dois estados e vinte municípios, sem testes de carga.

Como trabalhos futuros, propõem-se: replicar o nível Federal, por exemplo com replicação primário–reserva ou com um algoritmo de consenso como o Raft, para eliminar o ponto único de falha; autenticar os processos e criptografar o tráfego com TLS; ampliar o grafo para rotas entre estados e considerar o estoque na escolha da rota, completando a camada de roteamento que ficou como opcional; automatizar o ciclo mensal; substituir a persistência em arquivos por um armazenamento transacional local em cada nó; e desenvolver uma interface gráfica de acompanhamento.

## REFERÊNCIAS

BIRRELL, A. D.; NELSON, B. J. Implementing remote procedure calls. **ACM Transactions on Computer Systems**, New York, v. 2, n. 1, p. 39-59, Feb. 1984. DOI: https://doi.org/10.1145/2080.357392.

BRASIL. **Lei nº 8.080, de 19 de setembro de 1990**. Dispõe sobre as condições para a promoção, proteção e recuperação da saúde, a organização e o funcionamento dos serviços correspondentes e dá outras providências. Brasília, DF: Presidência da República, 1990. Disponível em: https://www.planalto.gov.br/ccivil_03/leis/l8080.htm. Acesso em: 8 dez. 2026.

COULOURIS, G.; DOLLIMORE, J.; KINDBERG, T.; BLAIR, G. **Sistemas distribuídos**: conceitos e projeto. 5. ed. Porto Alegre: Bookman, 2013.

DIJKSTRA, E. W. A note on two problems in connexion with graphs. **Numerische Mathematik**, Berlin, v. 1, n. 1, p. 269-271, 1959. DOI: https://doi.org/10.1007/BF01386390.

MICROSOFT. **Named pipes**. Redmond: Microsoft, [20--]. Disponível em: https://learn.microsoft.com/windows/win32/ipc/named-pipes. Acesso em: 8 dez. 2026.

STEVENS, W. R.; FENNER, B.; RUDOFF, A. M. **UNIX network programming**: the sockets networking API. 3. ed. Boston: Addison-Wesley, 2003. v. 1.

TANENBAUM, A. S.; BOS, H. **Sistemas operacionais modernos**. 4. ed. São Paulo: Pearson Education do Brasil, 2016.

TANENBAUM, A. S.; VAN STEEN, M. **Sistemas distribuídos**: princípios e paradigmas. 2. ed. São Paulo: Pearson Prentice Hall, 2007.

---

<sub>¹ ² Discentes da disciplina de Sistemas Distribuídos da Pontifícia Universidade Católica de Goiás (PUC Goiás), sob orientação do Prof. Claudio. Trabalho apresentado em 8 dez. 2026.</sub>
