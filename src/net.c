/*
 * net.c - TCP connection, protocol and receiver thread (Sprint 3).
 *
 * Threads:
 *   game thread      - calls net_send_move() and net_receive_move()
 *   receiver thread  - runs receiver_main(): reads lines from the socket
 *                      and pushes moves into the inbox
 *
 * Shared data (the inbox and the `closed` status) is only touched while
 * holding `lock`. `arrived` is the condition variable the game thread
 * waits on; the receiver signals it after every push and when it stops.
 */
#define _POSIX_C_SOURCE 200809L

#include "net.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define HELLO_LINE "HELLO DOTS 1"
#define INBOX_SIZE 64          /* a whole game has only 49 lines */

struct NetConn {
    int fd;                     /* the connected TCP socket          */
    pthread_t receiver;         /* the receiver thread               */
    int receiver_started;

    pthread_mutex_t lock;       /* protects everything below         */
    pthread_cond_t arrived;     /* signalled: new move or closed     */
    Move inbox[INBOX_SIZE];     /* circular queue of received moves  */
    int head;                   /* next move to take out             */
    int count;                  /* moves waiting in the inbox        */
    NetStatus closed;           /* NET_OK while the connection works */

    char buffer[NET_LINE_MAX * 2]; /* bytes received, not yet a line */
    int buffered;                  /* used only by one thread at a time */
};

/* ---------- protocol helpers ---------- */

int net_format_move(Move move, char *line, int size)
{
    return snprintf(line, (size_t)size, "MOVE %d %d %d %d\n",
                    move.r1, move.c1, move.r2, move.c2);
}

int net_parse_move(const char *line, Move *move)
{
    long values[4];
    const char *cursor;
    char *end;
    int i;

    if (strncmp(line, "MOVE ", 5) != 0) {
        return 0;
    }
    cursor = line + 5;
    for (i = 0; i < 4; i++) {
        values[i] = strtol(cursor, &end, 10);
        if (end == cursor) {
            return 0;                     /* no number here */
        }
        if (values[i] < -1000 || values[i] > 1000) {
            values[i] = -1;               /* surely off the board */
        }
        cursor = end;
    }
    if (*cursor != '\0') {
        return 0;                         /* extra text after the move */
    }
    move->r1 = (int)values[0];
    move->c1 = (int)values[1];
    move->r2 = (int)values[2];
    move->c2 = (int)values[3];
    return 1;
}

/* ---------- low-level socket I/O ---------- */

/* Sends all `length` bytes (send() may send only part of them). */
static int send_all(int fd, const char *data, int length)
{
    while (length > 0) {
        ssize_t sent = send(fd, data, (size_t)length, MSG_NOSIGNAL);
        if (sent < 0 && errno == EINTR) {
            continue;
        }
        if (sent <= 0) {
            return -1;
        }
        data += sent;
        length -= (int)sent;
    }
    return 0;
}

/*
 * Reads one '\n'-terminated line (without the '\n') into `line`.
 * Returns 1 on success, 0 if the peer closed, -1 on error or if a
 * line is longer than NET_LINE_MAX (which our protocol never sends).
 */
static int receive_line(NetConn *conn, char *line)
{
    for (;;) {
        char *newline = memchr(conn->buffer, '\n', (size_t)conn->buffered);
        ssize_t got;

        if (newline != NULL) {
            int length = (int)(newline - conn->buffer);
            if (length >= NET_LINE_MAX) {
                return -1;
            }
            memcpy(line, conn->buffer, (size_t)length);
            line[length] = '\0';
            conn->buffered -= length + 1;
            memmove(conn->buffer, newline + 1, (size_t)conn->buffered);
            return 1;
        }
        if (conn->buffered >= NET_LINE_MAX) {
            return -1;                  /* no newline in a long line */
        }
        got = recv(conn->fd, conn->buffer + conn->buffered,
                   sizeof conn->buffer - (size_t)conn->buffered, 0);
        if (got < 0 && errno == EINTR) {
            continue;
        }
        if (got == 0) {
            return 0;
        }
        if (got < 0) {
            return -1;
        }
        conn->buffered += (int)got;
    }
}

/* ---------- receiver thread ---------- */

/* Records why the connection ended and wakes the game thread. */
static void mark_closed(NetConn *conn, NetStatus why)
{
    pthread_mutex_lock(&conn->lock);
    if (conn->closed == NET_OK) {
        conn->closed = why;
    }
    pthread_cond_broadcast(&conn->arrived);
    pthread_mutex_unlock(&conn->lock);
}

static void *receiver_main(void *arg)
{
    NetConn *conn = arg;
    char line[NET_LINE_MAX];

    for (;;) {
        Move move;
        int result = receive_line(conn, line);

        if (result == 0) {
            mark_closed(conn, NET_CLOSED);
            return NULL;
        }
        if (result < 0) {
            mark_closed(conn, NET_ERROR);
            return NULL;
        }
        if (!net_parse_move(line, &move)) {
            mark_closed(conn, NET_PROTOCOL);
            return NULL;
        }

        pthread_mutex_lock(&conn->lock);          /* ---- critical section */
        if (conn->count == INBOX_SIZE) {          /* flooding: not a real game */
            pthread_mutex_unlock(&conn->lock);
            mark_closed(conn, NET_PROTOCOL);
            return NULL;
        }
        conn->inbox[(conn->head + conn->count) % INBOX_SIZE] = move;
        conn->count++;
        pthread_cond_signal(&conn->arrived);      /* wake the game thread */
        pthread_mutex_unlock(&conn->lock);        /* ---- end              */
    }
}

/* ---------- connection set-up ---------- */

static NetConn *new_connection(int fd)
{
    NetConn *conn = calloc(1, sizeof *conn);
    if (conn == NULL) {
        close(fd);
        return NULL;
    }
    conn->fd = fd;
    conn->closed = NET_OK;
    pthread_mutex_init(&conn->lock, NULL);
    pthread_cond_init(&conn->arrived, NULL);
    return conn;
}

/* Exchanges HELLO lines; `host_first` = 1 on the host. Then starts
 * the receiver thread. Returns 0 on success. */
static int handshake_and_start(NetConn *conn, int host_first)
{
    char line[NET_LINE_MAX];
    static const char hello[] = HELLO_LINE "\n";

    if (host_first && send_all(conn->fd, hello, (int)strlen(hello)) != 0) {
        return -1;
    }
    if (receive_line(conn, line) != 1 || strcmp(line, HELLO_LINE) != 0) {
        return -1;
    }
    if (!host_first && send_all(conn->fd, hello, (int)strlen(hello)) != 0) {
        return -1;
    }
    if (pthread_create(&conn->receiver, NULL, receiver_main, conn) != 0) {
        return -1;
    }
    conn->receiver_started = 1;
    return 0;
}

NetConn *net_host(unsigned short port)
{
    struct sockaddr_in address;
    int listener;
    int fd;
    int yes = 1;
    NetConn *conn;

    listener = socket(AF_INET, SOCK_STREAM, 0);
    if (listener < 0) {
        return NULL;
    }
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    memset(&address, 0, sizeof address);
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(port);
    if (bind(listener, (struct sockaddr *)&address, sizeof address) != 0
            || listen(listener, 1) != 0) {
        close(listener);
        return NULL;
    }
    do {
        fd = accept(listener, NULL, NULL);
    } while (fd < 0 && errno == EINTR);
    close(listener);                    /* only one opponent per game */
    if (fd < 0) {
        return NULL;
    }
    conn = new_connection(fd);
    if (conn != NULL && handshake_and_start(conn, 1) != 0) {
        net_close(conn);
        return NULL;
    }
    return conn;
}

NetConn *net_join(const char *host_ip, unsigned short port)
{
    struct sockaddr_in address;
    int fd;
    NetConn *conn;

    memset(&address, 0, sizeof address);
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    if (inet_pton(AF_INET, host_ip, &address.sin_addr) != 1) {
        return NULL;                    /* not a valid IPv4 address */
    }
    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        return NULL;
    }
    if (connect(fd, (struct sockaddr *)&address, sizeof address) != 0) {
        close(fd);
        return NULL;
    }
    conn = new_connection(fd);
    if (conn != NULL && handshake_and_start(conn, 0) != 0) {
        net_close(conn);
        return NULL;
    }
    return conn;
}

/* ---------- used by the game thread ---------- */

NetStatus net_send_move(NetConn *conn, Move move)
{
    char line[NET_LINE_MAX];
    int length = net_format_move(move, line, (int)sizeof line);

    return send_all(conn->fd, line, length) == 0 ? NET_OK : NET_ERROR;
}

NetStatus net_receive_move(NetConn *conn, Move *move)
{
    NetStatus status;

    pthread_mutex_lock(&conn->lock);
    while (conn->count == 0 && conn->closed == NET_OK) {
        pthread_cond_wait(&conn->arrived, &conn->lock);   /* sleeps, unlocks */
    }
    if (conn->count > 0) {                 /* a move wins over "closed" */
        *move = conn->inbox[conn->head];
        conn->head = (conn->head + 1) % INBOX_SIZE;
        conn->count--;
        status = NET_OK;
    } else {
        status = conn->closed;
    }
    pthread_mutex_unlock(&conn->lock);
    return status;
}

void net_close(NetConn *conn)
{
    if (conn == NULL) {
        return;
    }
    shutdown(conn->fd, SHUT_RDWR);         /* makes the receiver's recv() return */
    if (conn->receiver_started) {
        pthread_join(conn->receiver, NULL);
    }
    close(conn->fd);
    pthread_cond_destroy(&conn->arrived);
    pthread_mutex_destroy(&conn->lock);
    free(conn);
}
