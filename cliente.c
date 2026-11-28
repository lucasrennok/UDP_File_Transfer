/*
 * cliente.c — REQUISITA um arquivo ao servidor e o RECEBE de um nó.
 *
 * Envia "<arquivo> <ip_escuta> <porta_escuta>" ao servidor, recebe
 * "ACK <ip_no> <porta_no>" (ou "NGC") e então recebe o arquivo em pacotes,
 * confirmando cada um ("ACK <num>") ou pedindo reenvio ("NGC <num>").
 *
 * Uso: ./cliente <ip_servidor> <arquivo> [porta_escuta] [ip_escuta]
 *      (porta padrão: 1500, ip padrão: 127.0.0.1)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "common.h"

int main(int argc, char *argv[]) {
    if (argc < 3) {
        fprintf(stderr, "Uso: %s <ip_servidor> <arquivo> [porta_escuta] [ip_escuta]\n", argv[0]);
        return 1;
    }
    const char *ip_servidor = argv[1];
    const char *arquivo = argv[2];
    int porta_escuta = (argc >= 4) ? atoi(argv[3]) : SERVER_PORT;
    const char *ip_escuta = (argc >= 5) ? argv[4] : "127.0.0.1";

    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        perror("socket");
        return 1;
    }

    struct sockaddr_in local;
    montar_endereco(&local, NULL, porta_escuta);
    if (bind(sock, (struct sockaddr *)&local, sizeof(local)) < 0) {
        perror("bind");
        close(sock);
        return 1;
    }

    struct sockaddr_in servidor;
    if (montar_endereco(&servidor, ip_servidor, SERVER_PORT) != 0) {
        fprintf(stderr, "IP de servidor inválido.\n");
        close(sock);
        return 1;
    }

    /* ---- envia a requisição ao servidor ---- */
    char req[MAX_MSG];
    int rlen = snprintf(req, sizeof(req), "%s %s %d", arquivo, ip_escuta, porta_escuta);
    sendto(sock, req, (size_t)rlen + 1, 0, (struct sockaddr *)&servidor, sizeof(servidor));
    printf("Requisitado '%s' ao servidor.\n", arquivo);

    definir_timeout_recv(sock, 3);

    /* ---- espera a resposta do servidor (ACK <ip> <porta> | NGC) ---- */
    char resposta[MAX_MSG];
    int recebeu_resposta = 0;
    for (int t = 0; t < MAX_RETRIES && !recebeu_resposta; t++) {
        ssize_t n = recvfrom(sock, resposta, MAX_MSG - 1, 0, NULL, NULL);
        if (n < 0) {
            sendto(sock, req, (size_t)rlen + 1, 0,
                   (struct sockaddr *)&servidor, sizeof(servidor));
            continue;
        }
        resposta[n] = '\0';
        if (strncmp(resposta, "ACK", 3) == 0 || strncmp(resposta, "NGC", 3) == 0) {
            recebeu_resposta = 1;
        }
    }
    if (!recebeu_resposta) {
        fprintf(stderr, "Servidor não respondeu.\n");
        close(sock);
        return 1;
    }
    if (strncmp(resposta, "NGC", 3) == 0) {
        printf("Arquivo não existe ou já foi copiado.\n");
        close(sock);
        return 1;
    }
    printf("Servidor: %s\n", resposta);

    /* ---- recebe o arquivo do nó ---- */
    FILE *fp = fopen(arquivo, "wb");
    if (!fp) {
        perror(arquivo);
        close(sock);
        return 1;
    }

    int esperado = 0;
    int concluido = 0;
    int falhou = 0;

    while (!concluido) {
        char pacote[MAX_MSG];
        struct sockaddr_in no;
        socklen_t tam = sizeof(no);

        ssize_t n = -1;
        int tentativas = 0;
        while ((n = recvfrom(sock, pacote, MAX_MSG, 0,
                             (struct sockaddr *)&no, &tam)) < 0) {
            if (++tentativas >= MAX_RETRIES) break;
        }
        if (n < 0) {
            falhou = 1;
            break;
        }

        /* o header ocupa os primeiros LIMITE_DADOS bytes */
        char header[LIMITE_DADOS + 1];
        memcpy(header, pacote, LIMITE_DADOS);
        header[LIMITE_DADOS] = '\0';

        if (strncmp(header, "FIM", 3) == 0) {
            /* confirma o fim para liberar o nó e encerra */
            int num = 0;
            sscanf(header, "FIM %d", &num);
            char ack[32];
            int al = snprintf(ack, sizeof(ack), "ACK %d", num);
            sendto(sock, ack, (size_t)al + 1, 0, (struct sockaddr *)&no, sizeof(no));
            concluido = 1;
            break;
        }

        int num = -1, len = -1;
        char checksum[9] = "";
        if (sscanf(header, "DAT %d %d %8s", &num, &len, checksum) != 3 ||
            len < 0 || len > DADOS_POR_PACOTE) {
            continue; /* pacote inválido: ignora (o nó vai retransmitir) */
        }

        char esperado_cs[9];
        calcular_checksum(pacote + LIMITE_DADOS, len, esperado_cs, sizeof(esperado_cs));

        if (num == esperado && strcmp(checksum, esperado_cs) == 0) {
            fwrite(pacote + LIMITE_DADOS, 1, (size_t)len, fp);
            char ack[32];
            int al = snprintf(ack, sizeof(ack), "ACK %d", num);
            sendto(sock, ack, (size_t)al + 1, 0, (struct sockaddr *)&no, sizeof(no));
            esperado++;
        } else {
            char ngc[32];
            int gl = snprintf(ngc, sizeof(ngc), "NGC %d", esperado);
            sendto(sock, ngc, (size_t)gl + 1, 0, (struct sockaddr *)&no, sizeof(no));
        }
    }

    fclose(fp);
    if (falhou) {
        fprintf(stderr, "Transferência falhou (timeout).\n");
        close(sock);
        return 1;
    }
    printf("Arquivo '%s' recebido com sucesso!\n", arquivo);
    close(sock);
    return 0;
}
