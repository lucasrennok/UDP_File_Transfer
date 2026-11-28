#!/usr/bin/env bash
#
# DAST com Valgrind — transferência real em loopback sob o Memcheck do Valgrind.
# Falha se o Valgrind detectar erro de memória (leitura/escrita inválida ou
# vazamento definido) ou se o arquivo recebido diferir do original.
set -u
cd "$(dirname "$0")/.."

command -v valgrind >/dev/null 2>&1 || { echo "valgrind não instalado"; exit 1; }

echo ">> Compilando (build normal, para o Valgrind)..."
make clean >/dev/null 2>&1 || true
make || { echo "FALHA na compilação"; exit 1; }

VG="valgrind --leak-check=full --errors-for-leak-kinds=definite --error-exitcode=99"

PORT_SRV=1500
PORT_NODE=1501
PORT_CLI=1502
FILE=test_vg.bin
export BANCO_FILE=.vg_banco.txt

rm -rf .vg_recv && mkdir .vg_recv
head -c 20000 /dev/urandom > "$FILE"
echo "$FILE 127.0.0.1 $PORT_NODE" > "$BANCO_FILE"

echo ">> Subindo servidor e nó (sob valgrind)..."
$VG ./server "$PORT_SRV" > .vg_srv.log 2>&1 &
SRV=$!
sleep 2
$VG ./cliente2 127.0.0.1 "$PORT_NODE" > .vg_node.log 2>&1 &
NODE=$!
sleep 2

echo ">> Rodando cliente (sob valgrind)..."
( cd .vg_recv && $VG ../cliente 127.0.0.1 "$FILE" "$PORT_CLI" 127.0.0.1 > ../.vg_cli.log 2>&1 )
RC=$?

sleep 2
kill "$SRV" "$NODE" 2>/dev/null || true
wait 2>/dev/null || true

FALHOU=0

# O cliente sai normalmente: --error-exitcode=99 sinaliza erro do valgrind.
if [ "$RC" -eq 99 ]; then
  echo "!! Valgrind detectou erro no cliente:"
  cat .vg_cli.log
  FALHOU=1
elif [ "$RC" -ne 0 ]; then
  echo "!! Cliente retornou erro ($RC):"
  cat .vg_cli.log
  FALHOU=1
fi

# Servidor e nó são encerrados por sinal; procura erros de memória nos logs.
# (ignora "definitely lost: 0 bytes" — só conta leitura/escrita inválida ou
#  vazamento de bytes diferente de zero).
if grep -qE "Invalid read|Invalid write" .vg_srv.log .vg_node.log .vg_cli.log ||
   grep -qE "definitely lost: [1-9]" .vg_srv.log .vg_node.log .vg_cli.log; then
  echo "!! Valgrind detectou problema de memória:"
  grep -E "Invalid read|Invalid write|definitely lost: [1-9]" .vg_srv.log .vg_node.log .vg_cli.log
  FALHOU=1
fi

if ! cmp -s "$FILE" ".vg_recv/$FILE"; then
  echo "!! Arquivo recebido difere do original"
  FALHOU=1
fi

rm -rf .vg_recv .vg_srv.log .vg_node.log .vg_cli.log "$FILE" "$BANCO_FILE"

if [ "$FALHOU" -ne 0 ]; then
  echo "VALGRIND: FALHOU"
  exit 1
fi
echo "VALGRIND: OK — sem erros de memória e transferência íntegra"
