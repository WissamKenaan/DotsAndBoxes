# Sprint 3 two VM demonstration

The console integration uses Wissam's network module from `ab0d4a2`.
Loopback tests exercise two game processes on one Linux machine. They do
not replace the required demonstration on two separate virtual machines.
This procedure was performed on 2 December 2026; the results and screenshots are recorded in [SPRINT3_REVIEW.md](SPRINT3_REVIEW.md) and [screenshots/sprint3](screenshots/sprint3/).

## Prepare both machines

1. Shut down the existing Alpine game VM. In VirtualBox, create a **Full Clone**
   named `Alpine-DotsAndBoxes-Joiner`, generating new MAC addresses for all
   adapters. Keep the original VM and its disk.
2. Open **Tools > Network > NAT Networks** and create a NAT Network with DHCP
   enabled. For each VM, set **Settings > Network > Adapter 1 > Attached to**
   to **NAT Network** and select that same network. Plain **NAT** is a different
   setting and does not provide this shared network between the two guests.
3. Start both VMs. Switch to a spare console for a shell if the game auto-starts.
   In each checkout, run:

   ```sh
   git pull --ff-only
   git rev-parse HEAD
   apk add --no-cache build-base python3 gdb valgrind
   make clean
   make test
   make test-game
   python3 tests/test_modes.py
   make test-network
   make install
   ip -4 addr
   ```

   Run package installation and `make install` as root. Both machines must use
   the same final code revision. Record each VM's actual IPv4 address from
   its network adapter, excluding `127.0.0.1`. Do not assume either address.
4. Reboot both guests and verify auto-start shows choices **1 through 4** with
   no login or desktop. Installing the new binary is necessary for this check.

## Play and capture evidence

1. On the original VM select **3) Host a network game**. Capture the waiting
   message on TCP port 5555.
2. On the clone select **4) Join a network game** and enter the original VM's
   IPv4 address. Confirm the host says Player A and the joiner says Player B.
3. Play on the machine whose local player has the turn. After every move,
   compare boards and scores. Complete at least one box, then take the earned
   extra turn on the same machine while the opponent waits.
4. Capture **both VM windows during the same game state**, with window titles,
   the board and the score visible. Keep the original screenshots unedited.
5. Finish all 49 lines. Capture both final boards and the identical final score
   and winner. The total must be 20 boxes. A 10-10 tie is also a valid result.
6. Press Enter at the VM wrapper prompt and verify the four-choice menu returns.
   Start a second network game. At a local move prompt press Ctrl+D on that
   machine. The other machine should report **Opponent disconnected** when
   waiting for that move. Capture both outcomes.

If someone disconnects while the other player is typing, that player's terminal
input remains blocking until they enter a move or EOF. The next network
operation reports the connection failure. Host accept and the protocol handshake
also wait for a peer; Ctrl+C in a shell can cancel setup. These are limitations
of the current blocking interface, not an automatic reconnection feature.

## Evidence to return

Use descriptive filenames such as:

- `01_host_ip_and_revision.png` and `02_joiner_ip_and_revision.png`
- `03_host_menu_at_boot.png` and `04_joiner_menu_at_boot.png`
- `05_host_during_game.png` and `06_joiner_during_game.png`
- `07_host_final_score.png` and `08_joiner_final_score.png`
- `09_disconnect.png` and `10_menu_after_restart.png`

Record the date, both VM names, the actual guest IPs, exact revision and final
score beside the figures in the local report. Add Wissam's network/thread GDB,
Memcheck and DRD evidence with his explanations. Do not reuse Sprint 2 bot
screenshots as evidence of network play. Keep student IDs and submission
documents in the local submission package, as requested.
