/*
 * test_net.c - Unit tests for the network module (Sprint 3).
 *
 * Everything runs on this one machine: the "host" runs in a second
 * thread and the "joiner" in the main thread, connected through the
 * loopback address 127.0.0.1. This tests the real sockets, the real
 * handshake and the real receiver thread - only the cable is missing.
 */
#define _POSIX_C_SOURCE 200809L

#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include "board.h"
#include "net.h"

static int tests_run = 0;
static int tests_failed = 0;

#define CHECK(condition, description)                         \
    do {                                                      \
        tests_run++;                                          \
        if (condition) {                                      \
            printf("  PASS  %s\n", description);              \
        } else {                                              \
            tests_failed++;                                   \
            printf("  FAIL  %s  (%s:%d)\n", description,      \
                   __FILE__, __LINE__);                       \
        }                                                     \
    } while (0)

static unsigned short test_port;

static void sleep_ms(long ms)
{
    struct timespec t;
    t.tv_sec = ms / 1000;
    t.tv_nsec = (ms % 1000) * 1000000L;
    nanosleep(&t, NULL);
}

static int same_move(Move a, Move b)
{
    return a.r1 == b.r1 && a.c1 == b.c1 && a.r2 == b.r2 && a.c2 == b.c2;
}

static Move make_move(int r1, int c1, int r2, int c2)
{
    Move m;
    m.r1 = r1;
    m.c1 = c1;
    m.r2 = r2;
    m.c2 = c2;
    return m;
}

/* ---------- host thread ---------- */

static void *host_thread(void *arg)
{
    NetConn **result = arg;
    *result = net_host(test_port);
    return NULL;
}

/* Starts net_host() in a thread; returns once it is listening-ish. */
static void start_host(pthread_t *thread, NetConn **host)
{
    *host = NULL;
    pthread_create(thread, NULL, host_thread, host);
}

/* Joins, retrying while the host thread is still starting to listen. */
static NetConn *join_with_retry(void)
{
    int attempt;
    for (attempt = 0; attempt < 100; attempt++) {
        NetConn *conn = net_join("127.0.0.1", test_port);
        if (conn != NULL) {
            return conn;
        }
        sleep_ms(20);
    }
    return NULL;
}

/* A raw TCP client (not using net.c), to send hand-made bad data. */
static int raw_connect(void)
{
    struct sockaddr_in address;
    int attempt;

    memset(&address, 0, sizeof address);
    address.sin_family = AF_INET;
    address.sin_port = htons(test_port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    for (attempt = 0; attempt < 100; attempt++) {
        int fd = socket(AF_INET, SOCK_STREAM, 0);
        if (connect(fd, (struct sockaddr *)&address, sizeof address) == 0) {
            return fd;
        }
        close(fd);
        sleep_ms(20);
    }
    return -1;
}

static void raw_send(int fd, const char *text)
{
    ssize_t ignored = send(fd, text, strlen(text), MSG_NOSIGNAL);
    (void)ignored;
}

/* ---------- tests ---------- */

static void test_protocol(void)
{
    char line[NET_LINE_MAX];
    Move move;
    int length;

    printf("Protocol (format and parse):\n");

    length = net_format_move(make_move(0, 0, 0, 1), line, (int)sizeof line);
    CHECK(strcmp(line, "MOVE 0 0 0 1\n") == 0 && length == 13,
          "format writes \"MOVE 0 0 0 1\\n\"");

    CHECK(net_parse_move("MOVE 4 5 3 5", &move)
          && same_move(move, make_move(4, 5, 3, 5)),
          "parse reads a valid move");
    CHECK(net_parse_move("MOVE -1 0 0 0", &move) && move.r1 == -1,
          "parse keeps negative numbers (game.c rejects them later)");
    net_format_move(make_move(2, 3, 2, 4), line, (int)sizeof line);
    line[strlen(line) - 1] = '\0';
    CHECK(net_parse_move(line, &move) && same_move(move, make_move(2, 3, 2, 4)),
          "format then parse gives back the same move");

    CHECK(!net_parse_move("", &move), "rejects an empty line");
    CHECK(!net_parse_move("HELLO DOTS 1", &move), "rejects a non-MOVE line");
    CHECK(!net_parse_move("MOVE 0 0 0", &move), "rejects 3 numbers");
    CHECK(!net_parse_move("MOVE 0 0 0 1 2", &move), "rejects 5 numbers");
    CHECK(!net_parse_move("MOVE 0 0 0 x", &move), "rejects a letter");
    CHECK(!net_parse_move("move 0 0 0 1", &move), "rejects lowercase keyword");
    CHECK(net_parse_move("MOVE 99999999999 0 0 1", &move) && move.r1 == -1,
          "huge number becomes -1 (off the board), no overflow");
}

static void test_connection(void)
{
    pthread_t thread;
    NetConn *host;
    NetConn *joiner;
    Move got;
    int i;
    int in_order = 1;

    printf("Loopback game connection:\n");

    start_host(&thread, &host);
    joiner = join_with_retry();
    pthread_join(thread, NULL);
    CHECK(host != NULL && joiner != NULL, "host and joiner connect + handshake");
    if (host == NULL || joiner == NULL) {
        net_close(host);
        net_close(joiner);
        return;
    }

    CHECK(net_send_move(host, make_move(0, 0, 0, 1)) == NET_OK,
          "host (A) sends a move");
    CHECK(net_receive_move(joiner, &got) == NET_OK
          && same_move(got, make_move(0, 0, 0, 1)),
          "joiner (B) receives exactly that move");

    CHECK(net_send_move(joiner, make_move(3, 5, 4, 5)) == NET_OK,
          "joiner (B) sends a move back");
    CHECK(net_receive_move(host, &got) == NET_OK
          && same_move(got, make_move(3, 5, 4, 5)),
          "host (A) receives exactly that move");

    /* A whole game's worth of lines sent in one burst: the receiver
     * thread fills the inbox while nobody reads; order must be kept. */
    for (i = 0; i < 49; i++) {
        net_send_move(host, make_move(i / 7, i % 7, i, -i));
    }
    for (i = 0; i < 49; i++) {
        if (net_receive_move(joiner, &got) != NET_OK
                || !same_move(got, make_move(i / 7, i % 7, i, -i))) {
            in_order = 0;
        }
    }
    CHECK(in_order, "49 moves in a burst arrive complete and in order");

    net_close(host);
    CHECK(net_receive_move(joiner, &got) == NET_CLOSED,
          "joiner sees NET_CLOSED when the host leaves (no hang)");
    net_close(joiner);
}

static void test_bad_peers(void)
{
    pthread_t thread;
    NetConn *host;
    Move got;
    char reply[32];
    int fd;

    printf("Bad or broken opponents:\n");

    /* Wrong program on the other side: handshake must fail. */
    start_host(&thread, &host);
    fd = raw_connect();
    raw_send(fd, "HELLO CHESS 1\n");
    pthread_join(thread, NULL);
    CHECK(host == NULL, "host refuses a wrong HELLO");
    close(fd);

    /* Correct handshake, then garbage instead of a move. */
    start_host(&thread, &host);
    fd = raw_connect();
    memset(reply, 0, sizeof reply);
    CHECK(recv(fd, reply, sizeof reply - 1, 0) > 0
          && strcmp(reply, "HELLO DOTS 1\n") == 0,
          "host greets with \"HELLO DOTS 1\"");
    raw_send(fd, "HELLO DOTS 1\nMOVE 0 0 banana\n");
    pthread_join(thread, NULL);
    CHECK(host != NULL, "host accepts a correct HELLO");
    CHECK(host != NULL && net_receive_move(host, &got) == NET_PROTOCOL,
          "garbage move gives NET_PROTOCOL");
    net_close(host);
    close(fd);

    /* A move split across two TCP packets is still read correctly. */
    start_host(&thread, &host);
    fd = raw_connect();
    raw_send(fd, "HELLO DOTS 1\nMOVE 1 ");
    sleep_ms(50);
    raw_send(fd, "2 1 3\n");
    pthread_join(thread, NULL);
    CHECK(host != NULL && net_receive_move(host, &got) == NET_OK
          && same_move(got, make_move(1, 2, 1, 3)),
          "a move split over two packets is joined correctly");
    net_close(host);
    close(fd);

    /* Joining an address where nobody listens fails cleanly. */
    CHECK(net_join("not-an-ip", test_port) == NULL, "join rejects a bad IP text");
    net_close(NULL);
    CHECK(1, "net_close(NULL) is safe");
}

/*
 * Picks a port for this test run that nothing else is using.
 * Ports 20000-29999 are below Linux's automatic (ephemeral) range
 * 32768-60999, so outgoing connections never steal them mid-test.
 */
static unsigned short find_free_port(void)
{
    int offset;
    for (offset = 0; offset < 10000; offset++) {
        unsigned short port = (unsigned short)(20000 + (getpid() + offset) % 10000);
        struct sockaddr_in address;
        int yes = 1;
        int fd = socket(AF_INET, SOCK_STREAM, 0);
        int ok;

        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
        memset(&address, 0, sizeof address);
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_ANY);
        address.sin_port = htons(port);
        ok = bind(fd, (struct sockaddr *)&address, sizeof address) == 0;
        close(fd);
        if (ok) {
            return port;
        }
    }
    return NET_DEFAULT_PORT;
}

int main(void)
{
    test_port = find_free_port();

    test_protocol();
    test_connection();
    test_bad_peers();

    printf("\n%d checks, %d failed\n", tests_run, tests_failed);
    return tests_failed == 0 ? 0 : 1;
}
