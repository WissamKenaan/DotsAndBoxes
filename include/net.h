/*
 * net.h - Playing Dots and Boxes over a network (Sprint 3).
 *
 * Two machines connect with TCP. The machine that HOSTS waits for one
 * opponent and plays A (moves first); the machine that JOINS plays B.
 *
 * Protocol (one text line per message):
 *   host -> joiner   "HELLO DOTS 1"          handshake: same game, version 1
 *   joiner -> host   "HELLO DOTS 1"
 *   either way       "MOVE r1 c1 r2 c2"      the move just played
 *
 * Both machines run the same rules on their own copy of the board, so
 * they stay identical. Each move that arrives is validated again before
 * it is played (see game.c); an invalid one ends the game.
 *
 * MULTITHREADING: after the handshake, a separate RECEIVER THREAD reads
 * the socket and puts each move it receives into an inbox (a queue).
 * The game thread takes moves out of the inbox. The inbox is shared by
 * the two threads, so every access is protected by a mutex (lock), and
 * a condition variable lets the game thread sleep until a move arrives
 * or the connection closes.
 */
#ifndef NET_H
#define NET_H

#include "board.h"

#define NET_DEFAULT_PORT 5555
#define NET_LINE_MAX 64

typedef enum {
    NET_OK = 0,
    NET_CLOSED,     /* the opponent left (connection closed)        */
    NET_ERROR,      /* socket error                                  */
    NET_PROTOCOL    /* the opponent sent something that is not valid */
} NetStatus;

/* Opaque: the socket, the receiver thread and the locked inbox are
 * hidden inside net.c. */
typedef struct NetConn NetConn;

/*
 * Waits on `port` until one opponent connects and completes the
 * handshake. Returns the connection, or NULL on failure.
 * The host plays A.
 */
NetConn *net_host(unsigned short port);

/*
 * Connects to a host (IPv4 address such as "10.0.2.4") and completes
 * the handshake. Returns the connection, or NULL on failure.
 * The joiner plays B.
 */
NetConn *net_join(const char *host_ip, unsigned short port);

/* Sends the move we just played. */
NetStatus net_send_move(NetConn *conn, Move move);

/*
 * Blocks until the opponent's next move arrives (NET_OK, stored in
 * *move), or the connection ends (NET_CLOSED / NET_ERROR /
 * NET_PROTOCOL).
 */
NetStatus net_receive_move(NetConn *conn, Move *move);

/* Closes the socket, waits for the receiver thread, frees everything.
 * Safe to call with NULL. */
void net_close(NetConn *conn);

/* Protocol helpers (exposed so they can be unit-tested). */
int net_format_move(Move move, char *line, int size);   /* returns length */
int net_parse_move(const char *line, Move *move);        /* 1 = valid      */

#endif /* NET_H */
