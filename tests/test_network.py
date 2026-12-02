"""Real console host/join games, checked against an independent board model.

Run serially: these tests intentionally exercise the public default port 5555.
Use --valgrind to run both game processes under Memcheck as well.
"""

import queue
import random
import re
import socket
import subprocess
import sys
import threading
import time

from test_game import BOXES, HEADER, MOVES, ROOT, edge, read_board


COMMAND = [str(ROOT / "dotsboxes")]
if "--valgrind" in sys.argv:
    COMMAND = ["valgrind", "--leak-check=full", "--show-leak-kinds=all",
               "--errors-for-leak-kinds=all", "--error-exitcode=99"] + COMMAND
elif "--gdb" in sys.argv:
    COMMAND = ["gdb", "--return-child-result", "--batch",
               "-ex", "break net_send_move", "-ex", "run",
               "-ex", "print move", "-ex", "backtrace",
               "-ex", "disable 1", "-ex", "continue", "--args"] + COMMAND
TIMEOUT = 30
ADDRESS = ("127.0.0.1", 5555)


class Peer:
    def __init__(self):
        self.process = subprocess.Popen(COMMAND, stdin=subprocess.PIPE,
                                        stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                        text=True, bufsize=1, cwd=ROOT)
        self.lines = []
        self.output = queue.Queue()
        self.reader = threading.Thread(target=self._read, daemon=True)
        self.reader.start()

    def _read(self):
        try:
            for line in self.process.stdout:
                line = line.rstrip("\r\n")
                self.lines.append(line)
                self.output.put(line)
        finally:
            self.output.put(None)

    def send(self, text):
        self.process.stdin.write(text)
        self.process.stdin.flush()

    def until(self, *messages):
        deadline = time.monotonic() + TIMEOUT
        while True:
            try:
                line = self.output.get(timeout=max(0.01, deadline - time.monotonic()))
            except queue.Empty:
                raise AssertionError(f"Timed out waiting for {messages}: {self.lines[-20:]}") from None
            assert line is not None, f"Exited waiting for {messages}: {self.lines[-20:]}"
            if any(message in line for message in messages):
                return line
            assert time.monotonic() < deadline, f"No expected message: {messages}"

    def finish(self, status, answer_replay=True):
        if status == 0 and answer_replay and not self.process.stdin.closed:
            self.until("Play again?")
            self.send("n\n")
        actual = self.process.wait(timeout=TIMEOUT)
        self.reader.join(timeout=TIMEOUT)
        assert not self.reader.is_alive(), "output reader did not finish"
        assert actual == status, (actual, status, self.lines[-20:])
        transcript = "\n".join(self.lines)
        if "--valgrind" in sys.argv:
            assert "ERROR SUMMARY: 0 errors" in transcript, transcript[-2500:]
            assert "in use at exit: 0 bytes in 0 blocks" in transcript, transcript[-2500:]
        return transcript

    def close(self):
        if self.process.poll() is None:
            self.process.kill()
            self.process.wait(timeout=TIMEOUT)
        self.reader.join(timeout=TIMEOUT)
        self.process.stdin.close()
        self.process.stdout.close()


def connect_pair(host, joiner):
    host.send("3\n")
    host.until("Waiting for an opponent on port 5555...")
    # The message is printed before listen(). Retry through the actual menu,
    # rather than probing with a connection that would consume the only accept.
    deadline = time.monotonic() + TIMEOUT
    while True:
        joiner.send("4\n127.0.0.1\n")
        outcome = joiner.until("Connected. You are Player B.", "Could not start")
        if "Connected." in outcome:
            break
        assert time.monotonic() < deadline, "host never became available"
        time.sleep(0.02)
    host.until("Connected. You are Player A.")


def complete_game(label, moves):
    peers = {"A": Peer(), "B": Peer()}
    try:
        connect_pair(peers["A"], peers["B"])
        drawn, owners, player = set(), {}, "A"
        states = [(set(), {})]
        scores = [(0, 0)]
        extra_turns = doubles = 0
        for index, move in enumerate(moves):
            peer = peers[player]
            peer.until(f"Player {player}'s turn.")
            if index == 0:
                peer.send("hello\n")
                peer.until("Invalid move:")
                peer.until(f"Player {player}'s turn.")
            peer.send(" ".join(map(str, move)) + "\n")
            drawn.add(edge(move[:2], move[2:]))
            completed = [box for box, sides in BOXES.items()
                         if box not in owners and sides <= drawn]
            owners.update({box: player for box in completed})
            extra_turns += bool(completed) and index < len(moves) - 1
            doubles += len(completed) == 2
            states.append((drawn.copy(), owners.copy()))
            scores.append((sum(owner == "A" for owner in owners.values()),
                           sum(owner == "B" for owner in owners.values())))
            if not completed:
                player = "B" if player == "A" else "A"

        assert len(drawn) == 49 and len(owners) == 20
        assert extra_turns > 0, "fixture did not exercise extra turns"
        expected_score = f"Game over! Final score: A = {scores[-1][0]}, B = {scores[-1][1]}"
        winner = ("It's a tie!" if scores[-1][0] == scores[-1][1]
                  else f"Player {'A' if scores[-1][0] > scores[-1][1] else 'B'} wins!")
        for role, peer in peers.items():
            transcript = peer.finish(0)
            if "--gdb" in sys.argv:
                assert "Breakpoint 1, net_send_move" in transcript, transcript[-2500:]
                assert "run_network_game" in transcript and "game_run" in transcript
                print(f"GDB Player {role} evidence:")
                for line in peer.lines:
                    if "Breakpoint 1," in line or line.startswith(("$1 =", "#")):
                        print(line)
            assert expected_score in transcript and winner in transcript, (label, role)
            assert transcript.count("Game over!") == 1
            assert "Opponent disconnected" not in transcript
            pictures = [read_board(peer.lines[i + 1:i + 10])
                        for i, line in enumerate(peer.lines) if line == HEADER]
            assert pictures == states, f"{label}: {role} displayed a divergent board"
            a_scores = list(map(int, re.findall(r"Player A score: (\d+)", transcript)))
            b_scores = list(map(int, re.findall(r"Player B score: (\d+)", transcript)))
            assert list(zip(a_scores, b_scores)) == scores, f"{label}: {role} score drift"
            other = "B" if role == "A" else "A"
            assert f"Player {other}'s turn." not in transcript, "prompted for remote input"
        print(f"PASS {label}: {scores[-1]}, {extra_turns} extra turns, {doubles} double captures")
    finally:
        for peer in peers.values():
            peer.close()


def disconnect(local_role):
    peers = {"A": Peer(), "B": Peer()}
    try:
        connect_pair(peers["A"], peers["B"])
        if local_role == "B":
            peers["A"].until("Player A's turn.")
            peers["A"].send("0 0 0 1\n")
        peers[local_role].until(f"Player {local_role}'s turn.")
        peers[local_role].process.stdin.close()
        other = "B" if local_role == "A" else "A"
        assert "Input closed before the game finished" in peers[local_role].finish(1)
        transcript = peers[other].finish(1)
        assert "Opponent disconnected" in transcript and "Game over!" not in transcript
        print(f"PASS Player {local_role} EOF closes connection and releases waiting opponent")
    finally:
        for peer in peers.values():
            peer.close()


def menu_recovery():
    for label, payload, errors in [
        ("join IP EOF", "4\n", 0),
        ("invalid IPv4", "4\nnot-an-ip\n", 1),
        ("empty IPv4", "4\n\n", 1),
        ("overlong IP is one line", "4\n" + "1" * 300 + "\n", 1),
    ]:
        peer = Peer()
        try:
            peer.send(payload)
            peer.process.stdin.close()
            transcript = peer.finish(0)
            assert transcript.count("Could not start") == errors, label
            assert "Input closed at the menu" in transcript and HEADER not in transcript
            print(f"PASS {label}")
        finally:
            peer.close()

    with socket.socket() as listener:
        listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        listener.bind(ADDRESS)
        listener.listen(1)
        peer = Peer()
        try:
            peer.send("3\n")
            peer.process.stdin.close()
            transcript = peer.finish(0)
            assert "Could not start" in transcript and HEADER not in transcript
            print("PASS occupied host port returns to menu")
        finally:
            peer.close()


def bad_remote(label, messages):
    """A real join console must reject malformed or illegal host moves."""
    peer = Peer()
    try:
        with socket.socket() as listener:
            listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
            listener.bind(ADDRESS)
            listener.listen(1)
            listener.settimeout(TIMEOUT)
            peer.send("4\n127.0.0.1\n")
            with listener.accept()[0] as remote:
                remote.settimeout(TIMEOUT)
                remote.sendall(b"HELLO DOTS 1\n")
                with remote.makefile("rb") as incoming:
                    assert incoming.readline() == b"HELLO DOTS 1\n"
                    peer.until("Waiting for the opponent's move...")
                    for index, message in enumerate(messages):
                        remote.sendall(message)
                        if index < len(messages) - 1:
                            peer.until("Player B's turn.")
                            peer.send("0 1 0 2\n")
                            assert incoming.readline() == b"MOVE 0 1 0 2\n"
                            peer.until("Waiting for the opponent's move...")
                    transcript = peer.finish(1)
                    expected = "Opponent disconnected" if label == "malformed protocol" else "Opponent sent an invalid move"
                    assert expected in transcript and "Game over!" not in transcript
                    assert transcript.count(HEADER) == 1 + 2 * (len(messages) - 1)
        print(f"PASS {label}")
    finally:
        peer.close()


def main():
    if "--gdb" in sys.argv:
        lines = (ROOT / "tests/inputs/tie_game.txt").read_text().splitlines()[1:]
        complete_game("GDB network game", [tuple(map(int, line.split())) for line in lines])
        return
    count = 0
    for fixture in ("tie_game", "a_wins_game", "b_wins_game"):
        lines = (ROOT / f"tests/inputs/{fixture}.txt").read_text().splitlines()[1:]
        complete_game(fixture, [tuple(map(int, line.split())) for line in lines])
        count += 1
    for seed in range(10):
        moves = MOVES.copy()
        random.Random(seed).shuffle(moves)
        complete_game(f"random seed {seed}", moves)
        count += 1
    disconnect("A")
    disconnect("B")
    menu_recovery()
    for label, messages in [
        ("out-of-bounds remote move", [b"MOVE 9 0 9 1\n"]),
        ("diagonal remote move", [b"MOVE 0 0 1 1\n"]),
        ("duplicate remote move", [b"MOVE 0 0 0 1\n", b"MOVE 0 0 0 1\n"]),
        ("malformed protocol", [b"garbage\n"]),
    ]:
        bad_remote(label, messages)
    print(f"All {count + 11} network integration scenarios passed.")
    if "--valgrind" in sys.argv:
        print("All game processes reported 0 Memcheck errors and 0 bytes in use at exit.")


if __name__ == "__main__":
    main()
