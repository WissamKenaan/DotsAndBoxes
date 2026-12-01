# Network play and multithreading (Sprint 3)

Sprint 3 asks for two things:

1. **Network programming** – two players on two separate machines.
2. **Multithreading with locks** – for one aspect of the project.

Both live in one module: `include/net.h` + `src/net.c`, tested by `tests/test_net.c`.

## Roles of the two machines

| Machine | Menu choice | Plays | Socket calls |
|---|---|---|---|
| Host | Host a network game | A (moves first) | `socket` → `bind` → `listen` → `accept` |
| Joiner | Join a network game (types the host's IP) | B | `socket` → `connect` |

- TCP (`SOCK_STREAM`) is used because a lost or reordered move would make the two boards disagree. TCP delivers every byte, in order.
- Default port: `5555` (`NET_DEFAULT_PORT`).
- The host accepts exactly one opponent, then closes its listening socket.

## Protocol

Plain text, one message per line (ending in `\n`), so it can be read in GDB or with `nc`:

| Direction | Line | Meaning |
|---|---|---|
| host → joiner | `HELLO DOTS 1` | handshake: same game, protocol version 1 |
| joiner → host | `HELLO DOTS 1` | handshake reply |
| either way | `MOVE r1 c1 r2 c2` | the line the sender just played |

- Only the player whose turn it is sends. A player who completes a box keeps the turn, so they may send several `MOVE` lines in a row. Both sides know whose turn it is because they run the same rules.
- Each machine keeps its own copy of the board. A received move is checked again with `board_validate_move()` before it is played, so a buggy or hostile opponent cannot corrupt the board.
- TCP is a byte stream: one `MOVE` line may arrive split in two pieces, or two lines may arrive together. `receive_line()` buffers bytes until it sees `\n` (tested in `test_net.c`).

## Multithreading and locks

After the handshake, `net.c` starts a **receiver thread** (`pthread_create`).

| Thread | Job |
|---|---|
| Game thread (main) | shows the board, reads the local player's move, calls `net_send_move()` and `net_receive_move()` |
| Receiver thread | loops on `recv()`, turns each line into a `Move`, pushes it into the **inbox** |

The inbox is shared by both threads, so it is protected:

- **Mutex `lock`** – every read or write of `inbox`, `head`, `count` and `closed` happens between `pthread_mutex_lock` and `pthread_mutex_unlock`. Without it, both threads could change `count` at the same time and a move could be lost (a data race).
- **Condition variable `arrived`** – `net_receive_move()` waits with `pthread_cond_wait()` while the inbox is empty. The waiting thread sleeps (no busy loop, no CPU use) and the mutex is released while it sleeps. The receiver calls `pthread_cond_signal()` after each push, and `pthread_cond_broadcast()` when the connection ends, so the game never hangs if the opponent quits.
- **Clean shutdown** – `net_close()` calls `shutdown()` on the socket, which makes the receiver's blocked `recv()` return; then `pthread_join()` waits for the thread before the memory is freed.

Why a thread here: reading the network is a blocking call that can happen at any moment, independently of the game. The thread notices a disconnect immediately and keeps the game logic simple: the game just asks "give me the next move".

## Complexity

| Operation | Time | Space |
|---|---|---|
| `net_format_move` / `net_parse_move` | O(1) (fixed-length line) | O(1) |
| Push / pop in the inbox (circular queue) | O(1) | O(1) per move, 64 slots |
| Whole game over the network | O(E) messages, E = 49 lines | O(1) extra memory |

## Tests and tools

| Command | What it checks |
|---|---|
| `make test` | runs `test_net` along with the other suites: protocol parsing, real loopback connection (host in a thread, joiner in main), moves both ways, 49-move burst order, disconnect, wrong HELLO, garbage move, move split over two packets |
| `make drd` | Valgrind's **DRD** thread checker on `test_net`: reports data races and lock misuse (works on Alpine) |
| `make drd-demo` | runs DRD on `tests/race_demo.c`, a deliberately wrong program (two threads change one variable without a lock). DRD **must** report errors: this proves the checker really works |
| `make helgrind` | Valgrind's **Helgrind** thread checker on `test_net` (glibc systems only, see below) |
| `valgrind --leak-check=full ./test_net` | no leaks: every thread, mutex and socket is released |

### Results

| Check | Ubuntu 24.04 (glibc) | Alpine 3.24 VM (musl, Valgrind 3.25.1) |
|---|---|---|
| `test_net` | 25/25 (also 500 repeated + 200 parallel runs, 0 failures) | 25/25 |
| Memcheck on `test_net` | 0 errors, 0 bytes in use at exit | 0 errors, 5 allocs / 5 frees, no leaks possible |
| DRD on `test_net` | 0 errors | 0 errors |
| DRD on a race program (must fail) | 2 errors ("Conflicting load/store") | 2 errors ("Conflicting load/store") |
| Helgrind on `test_net` | 0 errors | Valgrind crashes (see below) |

Extra check (Ubuntu): removing the `pthread_mutex_lock`/`unlock` around the inbox push in `receiver_main()` makes DRD report "Conflicting store/load" immediately. The lock is what makes the code correct.

### Helgrind on Alpine

On the Alpine VM, `make helgrind` stops with `Helgrind: hg_main.c:5411 (hg_handle_client_request): Assertion 'found' failed`, an assertion inside Valgrind itself. The same crash happens with a program that only creates and joins one empty thread (no network code, no mutex), so it is an incompatibility between Helgrind and Alpine's musl C library, not a bug in this project. That is why the thread check uses DRD on Alpine, and Helgrind runs on Ubuntu in GitHub Actions (job `ubuntu-helgrind`).
