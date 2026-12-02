# Sprint 3 integration review

## Implemented behavior

Elias integrated Wissam's network API from `ab0d4a2` into the playable console
game. Menu choice 3 hosts on TCP port 5555 as A; choice 4 reads one IPv4 line
and joins as B. Failed setup returns to the menu. Long IP input is drained as
one line, and EOF during setup exits cleanly.

Each peer maintains its own `Game`. The local player uses the existing legal
input reader and applies a move through `game_play_move` before sending it.
The remote player waits for `net_receive_move`, checks the move against the
current board, then applies it through the same rules. A completed box retains
the turn without a separate network rule. Both peers display each board and
score update and announce a result only after all boxes are claimed.

The connected game has a single cleanup point calling `net_close`. Local EOF,
send failure, receive failure and illegal remote moves end with status 1.
Normal completion ends with status 0. No partial game is announced as a win.

## Responsibility split

| Member | Sprint 3 work |
|---|---|
| Wissam Kenaan | TCP protocol, opaque connection, receiver thread, mutex and condition variable, network unit tests, DRD and Helgrind work, `docs/NETWORK.md` |
| Elias El Khoury | Four-choice menu, host/join setup, network game loop and cleanup, console messages, real-process integration tests, CI integration, report and slide sections, demo procedure |

Wissam's `include/net.h`, `src/net.c`, `tests/test_net.c`, `tests/race_demo.c`
and network architecture document are preserved. Existing local and bot game
rules remain shared. The previous menu test's invalid choice 3 becomes 5,
because 3 is now a valid host choice. No project files are deleted.

## Automated validation

Run `make test-network` on Linux with port 5555 available. The 24 scenarios use
real console processes, not mocked network calls:

- Three complete fixtures cover a tie and a win by each player.
- Ten shuffled games compare every displayed board, box owner and score
  against an independent geometric model. All 13 full games cover 637 moves.
- Both players' EOF paths release the waiting peer, with no false winner.
- Five setup cases cover IP EOF, malformed/empty/overlong IP and a busy host port.
- Four simulated peer cases cover out-of-bounds, diagonal, duplicate and
  malformed protocol moves.

`python3 tests/test_network.py --valgrind` checks the same console paths under
Memcheck. `python3 tests/test_network.py --gdb` plays a complete 10-10 game and
stops at each peer's first `net_send_move`, printing the move and call stack.

CI runs the console integration on Alpine and Ubuntu. Alpine also runs the
existing 49 board checks, 20 bot checks, 25 network checks, 9 scripted checks,
107 reference-model scenarios and 38 menu/bot scenarios, followed by Memcheck,
DRD and GDB. Ubuntu runs Helgrind because of the documented Alpine/musl issue.

The first complete integration run passed both jobs:
[GitHub Actions run 46838198263](https://github.com/WissamKenaan/DotsAndBoxes/actions/runs/46838198263),
revision `3baeb4a3a07229e0fe7c47940d3d5e3b491e74f9`.
Its logs were downloaded for the local submission evidence. Later changes
strengthen explicit Memcheck and GDB output assertions without altering game code.

## Two VM demonstration status

**Performed on 2 December 2026** on the original Alpine VM and a full clone of
it (new MAC addresses), both attached to one VirtualBox NAT Network. Both ran
revision `85ed119` after `git pull`, `make clean`, `make test`,
`make test-network` (24 of 24 passed on the VM) and `make install`.
Screenshots are in [screenshots/sprint3](screenshots/sprint3/).

| Step | Observation | Screenshot |
|---|---|---|
| Boot | Both VMs show the four-choice menu on tty1 without a login prompt | `08a`, `08b` |
| Addresses | `ip -4 addr`: original 10.0.2.3, clone 10.0.2.4 | `09a`, `09b` |
| Reachability | `ping -c 3 10.0.2.3` from the clone: 3 of 3 packets, 0% loss | `10` |
| Host | Clone chooses 3: "Waiting for an opponent on port 5555...", then "Connected. You are Player A." | `11a` |
| Wrong address | Original chooses 4 with 10.0.2.3 (no game hosted there): "Could not start the network game", back to the menu | `11b` |
| Join | Original chooses 4 with 10.0.2.4: "Connected. You are Player B." | `11b` |
| First move | `4 4 4 5` typed on the clone appears on both boards; the original shows Player B's turn | `12a`, `12b` |
| Disconnect | Ctrl+D on the original ended the connected game | none |

All 49 moves were **not** played between the two VMs in this session.
Complete network games are covered by `make test-network`, which on the same
VM played 13 complete games between two real game processes over 127.0.0.1 and
compared every board and score.

Thread and memory evidence from the VM is in the same folder: `01` (25 network
unit checks), `02` and `03` (Helgrind crashes on Alpine even for an empty
thread), `04` (DRD and Memcheck on `test_net`: 0 errors), `05` (`make drd` 0
errors, `make drd-demo` catching the deliberate race) and `06` (24 network
scenarios). `13` is the passing GitHub Actions run for `85ed119`.

## Current limits

One opponent, numeric IPv4, fixed TCP port 5555, no reconnection or saved game.
Host accept, handshake and local terminal input are blocking. A remote close
while the local player is typing is handled by the next network operation.
