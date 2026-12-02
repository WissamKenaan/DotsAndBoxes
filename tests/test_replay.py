"""Replay belongs to the executable on Ubuntu and Alpine, in every mode."""

import re
import subprocess

from test_game import BOXES, GAME, HEADER, ROOT, edge, read_board
from test_network import Peer, connect_pair

TIE = (ROOT / "tests/inputs/tie_game.txt").read_text()
MOVES = [tuple(map(int, line.split())) for line in TIE.splitlines()[1:]]


def local_replays():
    cases = [
        ("N exits", TIE + "n\n", 1, 0),
        ("EOF after result", TIE, 1, 0),
        ("Enter replays", TIE + "\n" + TIE + "N\n", 2, 0),
        ("Y replays", TIE + "Y\n" + TIE + "n\n", 2, 0),
        ("whitespace reply", TIE + " \ty \t\n" + TIE + " n \n", 2, 0),
        ("invalid reply retries", TIE + "maybe\nyes\n" + "y" * 300 + "\ny\n" + TIE + "n\n", 2, 3),
    ]
    for label, payload, games, invalid in cases:
        result = subprocess.run([str(GAME)],input=payload,text=True,
                                capture_output=True,timeout=30,cwd=ROOT)
        assert result.returncode == 0 and not result.stderr, (label,result.stderr)
        assert result.stdout.count("Game over! Final score: A = 10, B = 10") == games, label
        assert result.stdout.count("Play again?") == games + invalid, label
        assert result.stdout.count("Invalid choice. Press Enter, Y or N.") == invalid, label
        assert result.stdout.count("Dots and Boxes\n") == games, label
        lines=result.stdout.splitlines()
        boards=[read_board(lines[i+1:i+10]) for i,line in enumerate(lines) if line==HEADER]
        assert len(boards)==50*games
        assert all(boards[i*50]==(set(),{}) for i in range(games)), "board was not reset"
        print(f"PASS {label}")


def bot_replay_and_change_mode():
    peer=Peer()
    try:
        # Feed coordinates only at actual human prompts, so none become replay
        # answers. Play a second bot game, then switch to two-player mode.
        for game in range(2):
            peer.send("2\n")
            drawn=set()
            while True:
                line=peer.until("Player A's turn.","Bot (Player B) plays:","Play again?")
                if line.startswith("Play again?"):
                    break
                if line.startswith("Bot"):
                    move=tuple(map(int,re.findall(r"\d+",line)))
                else:
                    move=next(move for move in MOVES if edge(move[:2],move[2:]) not in drawn)
                    peer.send(" ".join(map(str,move))+"\n")
                drawn.add(edge(move[:2],move[2:]))
            assert len(drawn)==49
            peer.send("y\n")
        peer.send(TIE+"n\n")
        transcript=peer.finish(0,answer_replay=False)
        assert transcript.count("Game over! Final score:")==3
        assert transcript.count("Play again?")==3
        lines=peer.lines
        pictures=[read_board(lines[i+1:i+10]) for i,line in enumerate(lines) if line==HEADER]
        assert len(pictures)==150 and all(pictures[i*50]==(set(),{}) for i in range(3))
        print("PASS bot replay then mode change resets the board and scores")
    finally:
        peer.close()


def network_replay():
    peers={"A":Peer(),"B":Peer()}
    try:
        for game in range(2):
            connect_pair(peers["A"],peers["B"])
            drawn,owners,player=set(),{},"A"
            for move in MOVES:
                peers[player].until(f"Player {player}'s turn.")
                peers[player].send(" ".join(map(str,move))+"\n")
                drawn.add(edge(move[:2],move[2:]))
                complete=[box for box,sides in BOXES.items() if box not in owners and sides <= drawn]
                owners.update({box:player for box in complete})
                if not complete:player="B" if player=="A" else "A"
            for peer in peers.values():
                peer.until("Game over! Final score: A = 10, B = 10")
                peer.until("Play again?")
                peer.send("y\n" if game==0 else "n\n")
        for role,peer in peers.items():
            transcript=peer.finish(0,answer_replay=False)
            assert transcript.count("Game over! Final score: A = 10, B = 10")==2
            assert transcript.count("Play again?")==2
            assert transcript.count(f"Connected. You are Player {role}.")==2
            pictures=[read_board(peer.lines[i+1:i+10]) for i,line in enumerate(peer.lines) if line==HEADER]
            assert len(pictures)==100 and pictures[0]==pictures[50]==(set(),{})
            assert "Opponent disconnected" not in transcript
        print("PASS host and joiner replay and reconnect for a fresh second network game")
    finally:
        for peer in peers.values():peer.close()


if __name__=="__main__":
    local_replays()
    bot_replay_and_change_mode()
    network_replay()
    print("All 8 replay scenarios passed across local, bot, host and join modes.")
