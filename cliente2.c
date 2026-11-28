/*
 * cliente2.c — nó que HOSPEDA arquivos e os envia a quem pede.
 *
 * Espera um "REQ <ip_cliente> <porta_cliente> <arquivo>" do servidor e então
 * envia o arquivo em pacotes (stop-and-wait: envia um pacote, espera o ACK,
 * retransmite em caso de timeout ou NGC).
 *
 * Pacote de dados: primeiros LIMITE_DADOS bytes = "DAT <num> <len> <checksum>"
 *                  (preenchido com espaços); os dados vêm a partir do byte 50.
 * Pacote final:    "FIM <num>".
 *
 * Uso: ./cliente2 <ip_servidor> [porta_escuta]   (porta padrão: 1500)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "common.h"

int main(int argc, char *argv[]) {
    if (argc < 2) {
        fprintf(stderr, "Uso: %s <ip_servidor> [porta_escuta]\n", argv[0]);
        return 1;
    }
    const char *ip_servidor = argv[1];
    int porta_escuta = (argc >= 3) ? atoi(argv[2]) : SERVER_PORT;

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
        fprintf(stderr, "IP de servidor inválido: %s\n", ip_servidor);
        close(sock);
        return 1;
    }

    printf("Nó escutando na porta %d. Aguardando requisição...\n", porta_escuta);

    char mensagem[MAX_MSG];
    while (1) {
        /* ---- espera um REQ do servidor (bloqueante, sem timeout) ---- */
        memset(mensagem, 0, sizeof(mensagem));
        struct sockaddr_in de;
        socklen_t tam = sizeof(de);
        ssize_t n = recvfrom(sock, mensagem, MAX_MSG - 1, 0,
                             (struct sockaddr *)&de, &tam);
        if (n < 0) continue;
        mensagem[n] = '\0';

        if (strncmp(mensagem, "REQ", 3) != 0) continue;

        char ip_cliente[MAX_IP], porta_cliente[MAX_PORTA], arquivo[MAX_NOME];
        if (sscanf(mensagem, "REQ %15s %5s %255s", ip_cliente, porta_cliente, arquivo) != 3) {
            printf("REQ mal formado, ignorado.\n");
            continue;
        }
        printf("Requisição: enviar '%s' para %s:%s\n", arquivo, ip_cliente, porta_cliente);

        struct sockaddr_in cliente;
        if (montar_endereco(&cliente, ip_cliente, atoi(porta_cliente)) != 0) {
            printf("IP de cliente inválido.\n");
            continue;
        }

        FILE *fp = fopen(arquivo, "rb");
        if (!fp) {
            perror(arquivo);
            continue;
        }

        /* confirma ao servidor (AC2) que vai atender — registra novo dono */
        char ac2[MAX_MSG];
        int aclen = snprintf(ac2, sizeof(ac2), "AC2 %s %s %s",
                             arquivo, ip_cliente, porta_cliente);
        sendto(sock, ac2, (size_t)aclen + 1, 0,
               (struct sockaddr *)&servidor, sizeof(servidor));

        definir_timeout_recv(sock, 2);

        int num = 0, ok = 1;
        char dados[DADOS_POR_PACOTE];
        for (;;) {
            size_t len = fread(dados, 1, sizeof(dados), fp);
            if (len == 0) break; /* fim do arquivo (usa retorno, não feof) */

            /* monta o pacote: header (50 bytes) + dados */
            char pacote[MAX_MSG];
            memset(pacote, ' ', LIMITE_DADOS);
            char checksum[9];
            calcular_checksum(dados, (int)len, checksum, sizeof(checksum));
            char header[LIMITE_DADOS];
            int hlen = snprintf(header, sizeof(header), "DAT %d %d %s",
                                num, (int)len, checksum);
            memcpy(pacote, header, (size_t)hlen);
            memcpy(pacote + LIMITE_DADOS, dados, len);

            /* stop-and-wait com retransmissão */
            int entregue = 0;
            for (int tentativa = 0; tentativa < MAX_RETRIES && !entregue; tentativa++) {
                sendto(sock, pacote, MAX_MSG, 0,
                       (struct sockaddr *)&cliente, sizeof(cliente));

                char resp[MAX_MSG];
                struct sockaddr_in rde;
                socklen_t rtam = sizeof(rde);
                ssize_t rn = recvfrom(sock, resp, MAX_MSG - 1, 0,
                                     (struct sockaddr *)&rde, &rtam);
                if (rn < 0) continue; /* timeout -> retransmite */
                resp[rn] = '\0';

                int ack_num = -1;
                if (sscanf(resp, "ACK %d", &ack_num) == 1 && ack_num == num) {
                    entregue = 1;
                }
                /* "NGC <num>" ou ACK fora de ordem -> apenas reenvia */
            }

            if (!entregue) {
                printf("Falha ao entregar o pacote %d após %d tentativas.\n",
                       num, MAX_RETRIES);
                ok = 0;
                break;
            }
            num++;
        }
        fclose(fp);

        /* pacote final */
        if (ok) {
            char fim[MAX_MSG];
            int flen = snprintf(fim, sizeof(fim), "FIM %d", num);
            for (int t = 0; t < MAX_RETRIES; t++) {
                sendto(sock, fim, (size_t)flen + 1, 0,
                       (struct sockaddr *)&cliente, sizeof(cliente));
                char resp[MAX_MSG];
                struct sockaddr_in rde;
                socklen_t rtam = sizeof(rde);
                ssize_t rn = recvfrom(sock, resp, MAX_MSG - 1, 0,
                                     (struct sockaddr *)&rde, &rtam);
                if (rn >= 0) break; /* cliente confirmou o fim de alguma forma */
            }
            printf("Envio de '%s' finalizado.\n", arquivo);
        }

        definir_timeout_recv(sock, 0); /* volta a bloquear esperando o próximo REQ */
        printf("Aguardando requisição...\n");
    }

    close(sock);
    return 0;
}
