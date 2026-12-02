/*
 * game.c - Turn management, scoring, and the main game loop.
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#include "bot.h"
#include "display.h"
#include "input.h"
#include "net.h"

/* A complete line is consumed for each choice, including invalid long lines. */
static GameMode read_game_mode(void)
{
    char line[128];

    for (;;) {
        char *end;
        long choice;

        display_menu();
        if (fgets(line, sizeof line, stdin) == NULL) {
            return GAME_EXIT;
        }
        if (strchr(line, '\n') == NULL && !feof(stdin)) {
            int ch;
            do {
                ch = getchar();
            } while (ch != '\n' && ch != EOF);
            display_invalid_choice();
            continue;
        }

        choice = strtol(line, &end, 10);
        while (isspace((unsigned char)*end)) {
            end++;
        }
        if (choice >= GAME_TWO_PLAYERS && choice <= GAME_NET_JOIN && *end == '\0') {
            return (GameMode)choice;
        }
        display_invalid_choice();
    }
}

void game_init(Game *game)
{
    board_init(&game->board);
    game->score_a = 0;
    game->score_b = 0;
    game->current_player = PLAYER_A;
}

static char other_player(char player)
{
    return player == PLAYER_A ? PLAYER_B : PLAYER_A;
}

int game_play_move(Game *game, Move move)
{
    int completed = board_apply_move(&game->board, move, game->current_player);

    if (game->current_player == PLAYER_A) {
        game->score_a += completed;
    } else {
        game->score_b += completed;
    }

    if (completed == 0) {
        game->current_player = other_player(game->current_player);
    }
    return completed;
}

int game_is_over(const Game *game)
{
    return board_is_full(&game->board);
}

char game_winner(const Game *game)
{
    if (game->score_a > game->score_b) {
        return PLAYER_A;
    }
    if (game->score_b > game->score_a) {
        return PLAYER_B;
    }
    return 0;
}

/*
 * Keeps asking the current player for a move until a legal one is
 * entered. Returns 1 when `move` holds a legal move, 0 on end of input.
 */
static int read_legal_move(const Game *game, Move *move)
{
    for (;;) {
        InputStatus input_status;
        MoveStatus move_status;

        display_turn_prompt(game->current_player);
        input_status = input_read_move(move);

        if (input_status == INPUT_EOF) {
            return 0;
        }
        if (input_status == INPUT_BAD_FORMAT) {
            display_invalid_move("Enter exactly four numbers, e.g. 0 0 0 1.");
            continue;
        }

        move_status = board_validate_move(&game->board, *move);
        if (move_status == MOVE_OK) {
            return 1;
        }
        display_invalid_move(board_status_message(move_status));
    }
}

/* Consume one IP line, draining an overlong line before returning to the menu.
 * Returns 0 on EOF, -1 for an invalid line, 1 for a complete address. */
static int read_host_ip(char *ip, int size)
{
    char *newline;

    display_network_ip_prompt();
    if (fgets(ip, size, stdin) == NULL) {
        return 0;
    }
    newline = strchr(ip, '\n');
    if (newline == NULL && !feof(stdin)) {
        int ch;
        do {
            ch = getchar();
        } while (ch != '\n' && ch != EOF);
        return -1;
    }
    ip[strcspn(ip, "\r\n")] = '\0';
    return 1;
}

/* Both peers apply the same validated moves through the existing rules.
 * The connection has one owner and a single cleanup point on every exit. */
static int run_network_game(NetConn *conn, char local_player)
{
    Game game;
    int result = 1;

    game_init(&game);
    display_network_connected(local_player);
    display_board(&game.board);
    display_scores(game.score_a, game.score_b);
    while (!game_is_over(&game)) {
        Move move;

        if (game.current_player == local_player) {
            if (!read_legal_move(&game, &move)) {
                display_input_closed();
                goto cleanup;
            }
            game_play_move(&game, move);
            if (net_send_move(conn, move) != NET_OK) {
                display_network_disconnected();
                goto cleanup;
            }
        } else {
            display_network_wait();
            if (net_receive_move(conn, &move) != NET_OK) {
                display_network_disconnected();
                goto cleanup;
            }
            if (board_validate_move(&game.board, move) != MOVE_OK) {
                display_network_invalid_move();
                goto cleanup;
            }
            game_play_move(&game, move);
        }
        display_board(&game.board);
        display_scores(game.score_a, game.score_b);
    }
    display_result(game.score_a, game.score_b);
    result = 0;

cleanup:
    net_close(conn);
    return result;
}

/* completed distinguishes a finished match from EOF at the mode menu. */
static int run_one_game(int *completed)
{
    Game game;
    Move move = {0, 0, 0, 0};
    GameMode mode;

    /* Failed setup returns to the mode menu without starting a partial game. */
    for (;;) {
        NetConn *conn;
        char ip[128];
        int ip_status;

        mode = read_game_mode();
        if (mode == GAME_NET_HOST) {
            display_network_host(NET_DEFAULT_PORT);
            conn = net_host(NET_DEFAULT_PORT);
        } else if (mode == GAME_NET_JOIN) {
            ip_status = read_host_ip(ip, (int)sizeof ip);
            if (ip_status == 0) {
                display_menu_closed();
                return 0;
            }
            conn = ip_status > 0 ? net_join(ip, NET_DEFAULT_PORT) : NULL;
        } else {
            break;
        }
        if (conn != NULL) {
            int result = run_network_game(conn, mode == GAME_NET_HOST ? PLAYER_A : PLAYER_B);
            *completed = result == 0;
            return result;
        }
        display_network_error();
    }

    if (mode == GAME_EXIT) {
        display_menu_closed();
        return 0;
    }

    game_init(&game);
    display_board(&game.board);

    while (!game_is_over(&game)) {
        if (mode == GAME_VS_BOT && game.current_player == PLAYER_B) {
            move = bot_choose_move(&game.board, PLAYER_B);
            display_bot_move(move);
        } else if (!read_legal_move(&game, &move)) {
            display_input_closed();
            return 1;
        }
        game_play_move(&game, move);
        display_scores(game.score_a, game.score_b);
        display_board(&game.board);
    }

    display_result(game.score_a, game.score_b);
    *completed = 1;
    return 0;
}

/* Read one complete answer. Invalid or overlong answers cannot leak into
 * the next menu. EOF and N exit; Enter and Y start a fresh mode selection. */
static int read_play_again(void)
{
    char line[128];

    for (;;) {
        char *answer;
        char *end;

        display_play_again();
        if (fgets(line, sizeof line, stdin) == NULL) {
            return 0;
        }
        if (strchr(line, '\n') == NULL && !feof(stdin)) {
            int ch;
            do {
                ch = getchar();
            } while (ch != '\n' && ch != EOF);
            display_invalid_replay_choice();
            continue;
        }
        answer = line;
        while (isspace((unsigned char)*answer)) {
            answer++;
        }
        end = answer + strlen(answer);
        while (end > answer && isspace((unsigned char)end[-1])) {
            *--end = '\0';
        }
        if (*answer == '\0') {
            return 1;
        }
        if (answer[1] == '\0') {
            if (*answer == 'y' || *answer == 'Y') {
                return 1;
            }
            if (*answer == 'n' || *answer == 'N') {
                return 0;
            }
        }
        display_invalid_replay_choice();
    }
}

int game_run(void)
{
    for (;;) {
        int completed = 0;
        int result = run_one_game(&completed);

        if (result != 0 || !completed || !read_play_again()) {
            return result;
        }
    }
}
