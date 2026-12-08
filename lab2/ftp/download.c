/*
 * download - cliente FTP simples (RFC 959)
 *
 * Uso: ./download ftp://[<user>:<password>@]<host>/<url-path>
 *
 * Passos:
 *   1. Separar o URL nas suas partes
 *   2. Descobrir o IP do servidor (DNS) e abrir a ligacao de controlo (porta 21)
 *   3. Fazer login (USER, PASS) e escolher o modo binario (TYPE I)
 *   4. Pedir o modo passivo (PASV) e abrir a ligacao de dados
 *   5. Pedir o ficheiro (RETR), guarda-lo e terminar (QUIT)
 */
#include <arpa/inet.h>
#include <ctype.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#define FTP_PORT 21
#define FIELD_SIZE 512
#define LINE_SIZE 1024
#define BLOCK_SIZE 65536
#define TIMEOUT_SECONDS 30

typedef struct {
    char user[FIELD_SIZE];
    char password[FIELD_SIZE];
    char host[FIELD_SIZE];
    char path[FIELD_SIZE];  /* ex.: pub/teste.txt */
    const char *filename;   /* ultima parte do path, ex.: teste.txt */
} Url;

/* ------------------------------ 1. URL ------------------------------ */

/* Copia len caracteres de src para dst, convertendo %XX no caracter
 * correspondente (ex.: %20 e' um espaco). Recusa caracteres de controlo,
 * porque um \r\n no meio do URL seria lido pelo servidor como outro comando. */
static int copy_field(char *dst, const char *src, size_t len) {
    size_t n = 0;

    for (size_t i = 0; i < len; i++) {
        unsigned char c = src[i];
        if (c == '%') {
            if (i + 2 >= len || !isxdigit((unsigned char)src[i + 1]) ||
                !isxdigit((unsigned char)src[i + 2]))
                return -1;
            char hex[3] = {src[i + 1], src[i + 2], '\0'};
            c = (unsigned char)strtol(hex, NULL, 16);
            i += 2;
        }
        if (iscntrl(c) || n + 1 >= FIELD_SIZE)
            return -1;
        dst[n++] = c;
    }
    dst[n] = '\0';
    return 0;
}

static int parse_url(const char *text, Url *url) {
    const char *prefix = "ftp://";
    if (strncmp(text, prefix, strlen(prefix)) != 0)
        return -1;

    const char *start = text + strlen(prefix);
    const char *slash = strchr(start, '/');  /* separa o host do caminho */
    if (slash == NULL)
        return -1;

    /* O '@' so' conta se estiver antes da primeira '/' */
    const char *host = start;
    const char *at = memchr(start, '@', slash - start);
    if (at != NULL) {
        const char *colon = memchr(start, ':', at - start);
        if (colon == NULL || copy_field(url->user, start, colon - start) < 0 ||
            copy_field(url->password, colon + 1, at - colon - 1) < 0)
            return -1;
        host = at + 1;
    } else {
        strcpy(url->user, "anonymous");
        strcpy(url->password, "anonymous");
    }

    if (copy_field(url->host, host, slash - host) < 0 ||
        copy_field(url->path, slash + 1, strlen(slash + 1)) < 0)
        return -1;

    const char *last = strrchr(url->path, '/');
    url->filename = last != NULL ? last + 1 : url->path;

    if (url->user[0] == '\0' || url->host[0] == '\0' || url->filename[0] == '\0' ||
        strcmp(url->filename, ".") == 0 || strcmp(url->filename, "..") == 0)
        return -1;
    return 0;
}

/* ---------------------------- 2. Ligacoes ---------------------------- */

/* Abre uma ligacao TCP. Usada para a ligacao de controlo e para a de dados. */
static int open_connection(struct in_addr ip, int port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket()");
        return -1;
    }

    /* Se o servidor deixar de responder, desistir em vez de ficar parado */
    struct timeval timeout = {.tv_sec = TIMEOUT_SECONDS};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

    struct sockaddr_in server;
    memset(&server, 0, sizeof(server));
    server.sin_family = AF_INET;
    server.sin_addr = ip;
    server.sin_port = htons(port);  /* ordem dos bytes usada na rede */

    if (connect(fd, (struct sockaddr *)&server, sizeof(server)) < 0) {
        perror("connect()");
        close(fd);
        return -1;
    }
    return fd;
}

/* ------------------------ 3. Comandos e respostas ------------------------ */

/* Envia um comando FTP. Todos os comandos terminam em \r\n. */
static int send_command(int control, const char *command, const char *argument) {
    char line[LINE_SIZE];
    int len = snprintf(line, sizeof(line), argument != NULL ? "%s %s\r\n" : "%s%s\r\n",
                       command, argument != NULL ? argument : "");

    printf("> %s %s\n", command,
           argument == NULL ? "" : strcmp(command, "PASS") == 0 ? "****" : argument);

    for (int sent = 0; sent < len;) {
        ssize_t n = send(control, line + sent, len - sent, MSG_NOSIGNAL);
        if (n <= 0) {
            perror("send()");
            return -1;
        }
        sent += n;
    }
    return 0;
}

/* Le uma linha, um byte de cada vez, ate' ao '\n'. O TCP e' um fluxo de bytes:
 * um recv() pode trazer meia linha ou varias linhas juntas. */
static int read_line(int control, char *line) {
    size_t len = 0;
    char c;

    while (1) {
        ssize_t n = recv(control, &c, 1, 0);
        if (n <= 0) {
            if (n < 0)
                perror("recv()");
            else
                fprintf(stderr, "O servidor fechou a ligacao de controlo\n");
            return -1;
        }
        if (c == '\n')
            break;
        if (c != '\r' && len < LINE_SIZE - 1)
            line[len++] = c;
    }
    line[len] = '\0';
    printf("< %s\n", line);
    return 0;
}

/* Le uma resposta completa e devolve o codigo (ex.: 220), ou -1 em caso de erro.
 * Resposta de uma linha:    "220 texto"
 * Resposta de varias linhas: comeca em "220-texto" e acaba em "220 texto" */
static int read_reply(int control, char *line) {
    if (read_line(control, line) < 0)
        return -1;
    if (!isdigit((unsigned char)line[0]) || !isdigit((unsigned char)line[1]) ||
        !isdigit((unsigned char)line[2])) {
        fprintf(stderr, "Resposta FTP invalida\n");
        return -1;
    }

    int code = atoi(line);
    if (line[3] == '-') {
        char end[5] = {line[0], line[1], line[2], ' ', '\0'};
        do {
            if (read_line(control, line) < 0)
                return -1;
        } while (strncmp(line, end, 4) != 0);
    }
    return code;
}

static int login(int control, const Url *url) {
    char line[LINE_SIZE];

    if (send_command(control, "USER", url->user) < 0)
        return -1;
    int code = read_reply(control, line);

    if (code == 331) {  /* 331 = falta a password */
        if (send_command(control, "PASS", url->password) < 0)
            return -1;
        code = read_reply(control, line);
    }
    return code == 230 ? 0 : -1;  /* 230 = login aceite */
}

/* ------------------------ 4. Modo passivo e dados ------------------------ */

/* Em modo passivo e' o servidor que fica 'a espera e o cliente que se liga.
 * Resposta: 227 Entering Passive Mode (h1,h2,h3,h4,p1,p2)
 * IP = h1.h2.h3.h4     porta = p1 * 256 + p2 */
static int open_data_connection(int control) {
    char line[LINE_SIZE];
    unsigned h1, h2, h3, h4, p1, p2;

    if (send_command(control, "PASV", NULL) < 0 || read_reply(control, line) != 227)
        return -1;

    const char *open = strchr(line, '(');
    if (open == NULL ||
        sscanf(open, "(%u,%u,%u,%u,%u,%u)", &h1, &h2, &h3, &h4, &p1, &p2) != 6 ||
        h1 > 255 || h2 > 255 || h3 > 255 || h4 > 255 || p1 > 255 || p2 > 255) {
        fprintf(stderr, "Resposta ao PASV invalida\n");
        return -1;
    }

    struct in_addr ip = {.s_addr = htonl(h1 << 24 | h2 << 16 | h3 << 8 | h4)};
    int port = p1 * 256 + p2;
    printf("  Ligacao de dados: %s, porta %d\n", inet_ntoa(ip), port);
    return open_connection(ip, port);
}

/* Le da ligacao de dados ate' o servidor a fechar, que e' o sinal de fim do ficheiro. */
static int save_file(int data, const char *filename) {
    static char block[BLOCK_SIZE];
    struct timeval start, end;
    long long total = 0;
    ssize_t n;

    FILE *file = fopen(filename, "wb");
    if (file == NULL) {
        perror("fopen()");
        return -1;
    }

    gettimeofday(&start, NULL);
    while ((n = recv(data, block, sizeof(block), 0)) > 0) {
        if (fwrite(block, 1, n, file) != (size_t)n)
            break;
        total += n;
    }
    gettimeofday(&end, NULL);

    if (n != 0)
        perror(n < 0 ? "recv()" : "fwrite()");
    if (fclose(file) != 0) {
        perror("fclose()");
        n = -1;
    }
    if (n != 0)
        return -1;

    double seconds = (end.tv_sec - start.tv_sec) + (end.tv_usec - start.tv_usec) / 1e6;
    printf("  %lld bytes em %.3f s", total, seconds);
    if (seconds > 0)
        printf(" (%.1f Mbit/s)", total * 8 / seconds / 1e6);
    printf("\n");
    return 0;
}

/* ----------------------------- 5. Download ----------------------------- */

/* Devolve 0 se correu bem, 550 se o ficheiro nao existe, -1 noutros erros. */
static int retrieve(int control, const char *path, const char *filename) {
    char line[LINE_SIZE];

    int data = open_data_connection(control);
    if (data < 0) {
        fprintf(stderr, "ERRO na fase: modo passivo / ligacao de dados\n");
        return -1;
    }

    int code = send_command(control, "RETR", path) < 0 ? -1 : read_reply(control, line);
    if (code != 150 && code != 125) {  /* 150/125 = a transferencia vai comecar */
        close(data);
        if (code != 550)
            fprintf(stderr, "ERRO na fase: pedido do ficheiro (RETR)\n");
        return code == 550 ? 550 : -1;
    }

    int saved = save_file(data, filename);
    close(data);
    if (saved < 0) {
        fprintf(stderr, "ERRO na fase: transferencia (ficheiro local incompleto)\n");
        return -1;
    }

    code = read_reply(control, line);
    if (code != 226 && code != 250) {  /* 226/250 = transferencia completa */
        fprintf(stderr, "ERRO na fase: confirmacao da transferencia\n");
        return -1;
    }
    return 0;
}

static int run_session(int control, const Url *url) {
    char line[LINE_SIZE];

    if (read_reply(control, line) != 220) {  /* 220 = servidor pronto */
        fprintf(stderr, "ERRO na fase: mensagem inicial do servidor\n");
        return -1;
    }
    if (login(control, url) < 0) {
        fprintf(stderr, "ERRO na fase: autenticacao\n");
        return -1;
    }
    if (send_command(control, "TYPE", "I") < 0 || read_reply(control, line) != 200) {
        fprintf(stderr, "ERRO na fase: modo binario (TYPE I)\n");
        return -1;
    }

    /* Primeiro o caminho relativo 'a pasta inicial do utilizador (RFC 1738).
     * Se nao existir, tentar a partir da raiz do servidor. */
    int result = retrieve(control, url->path, url->filename);
    if (result == 550 && url->path[0] != '/') {
        char absolute[FIELD_SIZE + 1];
        snprintf(absolute, sizeof(absolute), "/%s", url->path);
        result = retrieve(control, absolute, url->filename);
    }
    if (result == 550)
        fprintf(stderr, "ERRO na fase: pedido do ficheiro (nao existe ou sem permissao)\n");
    if (result != 0)
        return -1;

    if (send_command(control, "QUIT", NULL) == 0)
        read_reply(control, line);  /* 221 = adeus; o ficheiro ja' esta' guardado */
    return 0;
}

int main(int argc, char *argv[]) {
    Url url;

    setvbuf(stdout, NULL, _IOLBF, 0);  /* mostrar cada linha logo que e' escrita */

    if (argc != 2 || parse_url(argv[1], &url) < 0) {
        fprintf(stderr, "Uso: %s ftp://[<user>:<password>@]<host>/<url-path>\n", argv[0]);
        return 1;
    }
    printf("Host: %s\nUtilizador: %s\nCaminho: %s\nFicheiro: %s\n", url.host, url.user,
           url.path, url.filename);

    struct hostent *h = gethostbyname(url.host);  /* pergunta ao DNS */
    if (h == NULL || h->h_addrtype != AF_INET) {
        fprintf(stderr, "ERRO na fase: DNS (%s)\n", h == NULL ? hstrerror(h_errno) : "sem IPv4");
        return 1;
    }
    struct in_addr ip;
    memcpy(&ip, h->h_addr_list[0], sizeof(ip));
    printf("IP: %s\n", inet_ntoa(ip));

    int control = open_connection(ip, FTP_PORT);
    if (control < 0) {
        fprintf(stderr, "ERRO na fase: ligacao de controlo\n");
        return 1;
    }

    int result = run_session(control, &url);
    close(control);
    if (result < 0)
        return 1;
    printf("Download concluido: %s\n", url.filename);
    return 0;
}
