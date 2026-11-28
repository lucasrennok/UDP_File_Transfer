#!/usr/bin/env bash
#
# DAST — análise dinâmica da transferência de ponta a ponta.
# Compila com AddressSanitizer + UBSan e faz uma transferência real em loopback
# (servidor + nó + cliente em 127.0.0.1). Falha se:
#   - algum sanitizer detectar erro de memória / comportamento indefinido;
#   - o cliente retornar erro;
#   - o arquivo recebido for diferente do original.
set -u
cd "$(dirname "$0")/.."

export ASAN_OPTIONS="detect_leaks=0:abort_on_error=1"
export UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1"

echo ">> Compilando com sanitizers..."
make clean >/dev/null 2>&1 || true
make SAN=1 || { echo "FALHA na compilação"; exit 1; }

PORT_SRV=1500
PORT_NODE=1501
PORT_CLI=1502
FILE=test_ci.bin
export BANCO_FILE=.ci_banco.txt   # não mexe no banco.txt de verdade

rm -rf .ci_recv && mkdir .ci_recv
head -c 30000 /dev/urandom > "$FILE"
echo "$FILE 127.0.0.1 $PORT_NODE" > "$BANCO_FILE"

echo ">> Subindo servidor e nó..."
./server "$PORT_SRV" > .ci_srv.log 2>&1 &
SRV=$!
sleep 1
./cliente2 127.0.0.1 "$PORT_NODE" > .ci_node.log 2>&1 &
NODE=$!
sleep 1

echo ">> Rodando cliente (recebendo o arquivo)..."
( cd .ci_recv && ../cliente 127.0.0.1 "$FILE" "$PORT_CLI" 127.0.0.1 > ../.ci_cli.log 2>&1 )
RC=$?

sleep 1
kill "$SRV" "$NODE" 2>/dev/null || true
wait 2>/dev/null || true

FALHOU=0

if grep -qE "AddressSanitizer|runtime error|UndefinedBehaviorSanitizer" .ci_srv.log .ci_node.log .ci_cli.log; then
  echo "!! Sanitizer detectou erro:"
  grep -E "AddressSanitizer|runtime error|UndefinedBehaviorSanitizer" .ci_srv.log .ci_node.log .ci_cli.log
  FALHOU=1
fi

if [ "$RC" -ne 0 ]; then
  echo "!! Cliente retornou erro ($RC)"
  cat .ci_cli.log
  FALHOU=1
fi

if ! cmp -s "$FILE" ".ci_recv/$FILE"; then
  echo "!! Arquivo recebido difere do original"
  FALHOU=1
fi

# limpeza
rm -rf .ci_recv .ci_srv.log .ci_node.log .ci_cli.log "$FILE" "$BANCO_FILE"

if [ "$FALHOU" -ne 0 ]; then
  echo "DAST: FALHOU"
  exit 1
fi
echo "DAST: OK — transferência íntegra e sem erros de sanitizer"
