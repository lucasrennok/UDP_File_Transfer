/*
 * server.c — "banco" que indica qual nó possui cada arquivo.
 *
 * Fluxo:
 *   - recebe de um cliente:  "<arquivo> <ip_cliente> <porta_cliente>"
 *   - procura o arquivo em banco.txt (formato: "arquivo ip porta" por linha)
 *   - responde ao cliente:   "ACK <ip_no> <porta_no>"  (ou "NGC")
 *   - avisa o nó dono:        "REQ <ip_cliente> <porta_cliente> <arquivo>"
 *   - recebe do nó:           "AC2 <arquivo> <ip_cliente> <porta_cliente>"
 *                             e registra o novo dono em banco.txt
 *
 * Uso: ./server [porta]        (porta padrão: 1500)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "common.h"

static const char *banco_path(void) {
    const char *p = getenv("BANCO_FILE");
    return (p && *p) ? p : "banco.txt";
}

static int procurar_no_banco(const char *arquivo, char *ip_out, char *porta_out) {
    FILE *banco = fopen(banco_path(), "r");
    if (!banco) {
        perror("banco.txt");
        return 0;
    }
    char nome[MAX_NOME], ip[MAX_IP], porta[MAX_PORTA];
    int achou = 0;
    /* %Ns limita a leitura ao tamanho do buffer (evita estouro — CWE-120). */
    while (fscanf(banco, "%255s %15s %5s", nome, ip, porta) == 3) {
        if (strcmp(nome, arquivo) == 0) {
            snprintf(ip_out, MAX_IP, "%s", ip);
            snprintf(porta_out, MAX_PORTA, "%s", porta);
            achou = 1;
            break;
        }
    }
    fclose(banco);
    return achou;
}

static void registrar_dono(const char *arquivo, const char *ip, const char *porta) {
    FILE *banco = fopen(banco_path(), "a");
    if (!banco) {
        perror("banco.txt");
        return;
    }
    fprintf(banco, "%s %s %s\n", arquivo, ip, porta);
    fclose(banco);
}

int main(int argc, char *argv[]) {
    int porta_servidor = (argc >= 2) ? atoi(argv[1]) : SERVER_PORT;

    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        perror("socket");
        return 1;
    }

    struct sockaddr_in servidor;
    montar_endereco(&servidor, NULL, porta_servidor); /* INADDR_ANY */

    if (bind(sock, (struct sockaddr *)&servidor, sizeof(servidor)) < 0) {
        perror("bind");
        close(sock);
        return 1;
    }

    printf("Servidor online na porta %d\n", porta_servidor);

    char mensagem[MAX_MSG];
    while (1) {
        memset(mensagem, 0, sizeof(mensagem));

        struct sockaddr_in remetente;
        socklen_t tam = sizeof(remetente);
        ssize_t n = recvfrom(sock, mensagem, MAX_MSG - 1, 0,
                             (struct sockaddr *)&remetente, &tam);
        if (n < 0) {
            continue;
        }
        mensagem[n] = '\0';
        printf("Recebido: %s\n", mensagem);

        /* Confirmação do nó: "AC2 <arquivo> <ip_cliente> <porta_cliente>" */
        if (strncmp(mensagem, "AC2", 3) == 0) {
            char arquivo[MAX_NOME], ip[MAX_IP], porta[MAX_PORTA];
            if (sscanf(mensagem, "AC2 %255s %15s %5s", arquivo, ip, porta) == 3) {
                registrar_dono(arquivo, ip, porta);
                printf("Registrado novo dono: %s -> %s:%s\n", arquivo, ip, porta);
            }
            continue;
        }

        /* Requisição de cliente: "<arquivo> <ip_cliente> <porta_cliente>" */
        char arquivo[MAX_NOME], ip_cliente[MAX_IP], porta_cliente[MAX_PORTA];
        if (sscanf(mensagem, "%255s %15s %5s", arquivo, ip_cliente, porta_cliente) != 3) {
            printf("Requisição mal formada, ignorada.\n");
            continue;
        }

        struct sockaddr_in cliente;
        if (montar_endereco(&cliente, ip_cliente, atoi(porta_cliente)) != 0) {
            printf("IP de cliente inválido: %s\n", ip_cliente);
            continue;
        }

        char ip_no[MAX_IP], porta_no[MAX_PORTA];
        if (procurar_no_banco(arquivo, ip_no, porta_no)) {
            /* responde ao cliente quem tem o arquivo */
            char resp[MAX_MSG];
            int len = snprintf(resp, sizeof(resp), "ACK %s %s", ip_no, porta_no);
            sendto(sock, resp, (size_t)len + 1, 0,
                   (struct sockaddr *)&cliente, sizeof(cliente));
            printf("Para cliente: %s\n", resp);

            /* avisa o nó dono para enviar o arquivo ao cliente */
            struct sockaddr_in no;
            if (montar_endereco(&no, ip_no, atoi(porta_no)) == 0) {
                char req[MAX_MSG];
                int rlen = snprintf(req, sizeof(req), "REQ %s %s %s",
                                    ip_cliente, porta_cliente, arquivo);
                dormir_segundos(0.2);
                sendto(sock, req, (size_t)rlen + 1, 0,
                       (struct sockaddr *)&no, sizeof(no));
                printf("Para nó: %s\n", req);
            }
        } else {
            sendto(sock, "NGC", 4, 0, (struct sockaddr *)&cliente, sizeof(cliente));
            printf("Arquivo '%s' não encontrado.\n", arquivo);
        }
    }

    close(sock);
    return 0;
}
