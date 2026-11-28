/*
 * common.h — utilidades compartilhadas pelos programas de transferência UDP.
 * Funções seguras para resolver endereços, dormir e configurar timeout de recv.
 */
#ifndef COMMON_H
#define COMMON_H

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define SERVER_PORT 1500              /* porta padrão do servidor */
#define MAX_MSG 1024                  /* tamanho fixo do pacote */
#define LIMITE_DADOS 50               /* offset onde começam os dados */
#define DADOS_POR_PACOTE (MAX_MSG - LIMITE_DADOS) /* bytes de dados por pacote */
#define MAX_IP 16                     /* "255.255.255.255" + '\0' */
#define MAX_PORTA 6                   /* "65535" + '\0' */
#define MAX_NOME 256                  /* nome de arquivo */
#define MAX_RETRIES 15                /* tentativas antes de desistir */

/* Converte "a.b.c.d" em sockaddr_in. ip == NULL => INADDR_ANY.
 * Retorna 0 em sucesso, -1 em erro (sem encerrar o programa). */
static inline int montar_endereco(struct sockaddr_in *addr, const char *ip, int port) {
    memset(addr, 0, sizeof(*addr));
    addr->sin_family = AF_INET;
    addr->sin_port = htons((uint16_t)port);
    if (ip == NULL) {
        addr->sin_addr.s_addr = htonl(INADDR_ANY);
        return 0;
    }
    if (inet_pton(AF_INET, ip, &addr->sin_addr) != 1) {
        return -1;
    }
    return 0;
}

/* Pausa por alguns segundos sem busy-wait (usa tempo real, não CPU). */
static inline void dormir_segundos(double segundos) {
    struct timespec ts;
    ts.tv_sec = (time_t)segundos;
    ts.tv_nsec = (long)((segundos - (double)ts.tv_sec) * 1e9);
    nanosleep(&ts, NULL);
}

/* Define um timeout de recepção no socket para que recvfrom não bloqueie
 * para sempre (evita CWE-835 — loop infinito sem progresso). */
static inline void definir_timeout_recv(int sock, int segundos) {
    struct timeval tv;
    tv.tv_sec = segundos;
    tv.tv_usec = 0;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
}

/* Checksum simples e determinístico sobre os `len` bytes de dados:
 * soma 32 bits codificada em 8 dígitos hexadecimais (sem bytes nulos,
 * seguro para strcmp). Escreve em `out` (precisa de >= 9 bytes). */
static inline void calcular_checksum(const char *dados, int len, char *out, size_t out_sz) {
    uint32_t soma = 0;
    for (int i = 0; i < len; i++) {
        soma += (unsigned char)dados[i];
    }
    snprintf(out, out_sz, "%08x", soma);
}

#endif /* COMMON_H */
