# :satellite: Transferência Confiável de Arquivos P2P sobre UDP

Transferência de arquivos ponto a ponto sobre **UDP**, com uma camada de
confiabilidade feita à mão (número de pacote, confirmação/ACK, checksum,
retransmissão por timeout). A ideia lembra um torrent simplificado: um
**servidor** funciona como "banco" que sabe qual **nó** possui cada arquivo, e os
nós trocam os arquivos entre si.

## :jigsaw: Como funciona

Três programas:

- **`server`** — o banco. Recebe pedidos, consulta `banco.txt` (que lista
  `arquivo ip porta` por linha) e diz ao cliente qual nó tem o arquivo, avisando
  esse nó para enviá-lo.
- **`cliente2`** — um nó que **hospeda** arquivos e os **envia** sob demanda.
- **`cliente`** — quem **pede** e **recebe** um arquivo.

Fluxo resumido:

```
cliente --("arquivo ip porta")-->  server
server  --("ACK ip_no porta_no")-> cliente
server  --("REQ ip porta arquivo")-> cliente2 (nó dono)
cliente2 --(pacotes DAT + dados)--> cliente   (stop-and-wait)
cliente  --("ACK n" / "NGC n")----> cliente2
cliente2 --("AC2 arquivo ip porta")-> server  (registra novo dono)
```

Cada pacote de dados tem 1024 bytes: os primeiros 50 são o cabeçalho
(`DAT <num> <len> <checksum>`) e o restante são os dados. O fim é sinalizado por
um pacote `FIM <num>`.

## :hammer_and_wrench: Compilar

Requer **gcc** e **make** (Linux).

```sh
make              # build normal (com -Wall -Wextra -Werror)
make SAN=1        # build com AddressSanitizer + UBSan (para testes)
make clean
```

## :rocket: Rodar

### Em três máquinas (uso original)

1. Coloque `server` e o `banco.txt` na máquina 1.
2. Coloque `cliente2` e os arquivos a compartilhar na máquina 2 (ajuste o
   `banco.txt` com o IP e porta dessa máquina).
3. Coloque `cliente` na máquina 3.

```sh
# máquina 1
./server                         # porta padrão 1500

# máquina 2 (nó que tem o arquivo)
./cliente2 <ip_do_servidor>      # escuta na porta 1500

# máquina 3 (quem quer baixar)
./cliente <ip_do_servidor> <arquivo> [porta_escuta] [ip_escuta]
```

### Em uma única máquina (loopback, para testar)

Como as portas agora são configuráveis, dá para rodar tudo em `127.0.0.1`:

```sh
echo "meuarquivo.bin 127.0.0.1 1501" > banco.txt
./server 1500 &
./cliente2 127.0.0.1 1501 &            # nó escuta na 1501
mkdir -p recebidos && cd recebidos
../cliente 127.0.0.1 meuarquivo.bin 1502 127.0.0.1
```

> Rode o `cliente` em uma pasta diferente da do arquivo original para não
> sobrescrevê-lo.

## :shield: Segurança e confiabilidade (o que foi corrigido)

Esta versão corrigiu uma série de problemas da implementação original:

- **Estouros de buffer (CWE-120/787):** buffers de IP/porta/nome agora têm o
  tamanho certo; toda cópia e leitura é limitada (`snprintf`, `%Ns` no `fscanf`,
  validação de tamanho antes de copiar).
- **Timeout real (CWE-835):** o `recvfrom` usa `SO_RCVTIMEO` e há retransmissão
  com limite de tentativas — perder um pacote não trava mais o programa.
- **Leitura de arquivo/banco:** o controle de fim usa o retorno de
  `fread`/`fscanf` em vez de `feof` (que processava o último registro duas vezes).
- **Envio com tamanho correto:** acabou o `sizeof(buf)+1` que lia/enviava 1 byte
  além do buffer.
- **Sem busy-wait:** o temporizador usa `nanosleep` (tempo real) em vez de
  `clock()` em laço a 100% de CPU.
- **Checksum determinístico** (soma 32 bits em hexadecimal, sem bytes nulos).
- **`inet_pton`** no lugar do obsoleto `gethostbyname`.
- **Estado por mensagem:** o registro do novo dono vai no próprio `AC2`, sem
  depender de variáveis globais compartilhadas entre requisições.

## :microscope: SAST e DAST (CI)

O pipeline (`.github/workflows/ci.yml`) roda a cada push/PR:

- **Build + cppcheck** — compila com `-Werror` (qualquer warning quebra o build)
  e roda análise estática com cppcheck.
- **SAST (Semgrep)** — regras locais de C em `.semgrep.yml` (padrões inseguros:
  `gets`, `strcpy`, `sprintf`, `scanf` sem largura, `system`, etc.) mais as
  regras públicas `p/c` (informativas).
- **DAST (sanitizers)** — compila com **AddressSanitizer + UBSan** e executa uma
  transferência real em loopback (`tests/run_transfer.sh`); falha se algum
  sanitizer detectar erro de memória ou se o arquivo recebido diferir.
- **DAST (Valgrind)** — a mesma transferência rodando sob o **Valgrind/Memcheck**
  (`tests/run_valgrind.sh`); falha em leitura/escrita inválida ou vazamento.

Para rodar os testes dinâmicos localmente:

```sh
bash tests/run_transfer.sh    # AddressSanitizer + UBSan
bash tests/run_valgrind.sh    # Valgrind (precisa do valgrind instalado)
```

## :open_file_folder: Estrutura

```
server.c        # o banco
cliente.c       # recebe um arquivo
cliente2.c      # envia um arquivo
common.h        # utilidades seguras (endereço, timeout, checksum)
Makefile
banco.txt       # exemplo de banco (arquivo ip porta)
tests/run_transfer.sh   # teste de transferência (DAST — sanitizers)
tests/run_valgrind.sh   # teste de transferência (DAST — valgrind)
.semgrep.yml    # regras de SAST
.github/workflows/ci.yml
```
