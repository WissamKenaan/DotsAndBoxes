/*
 * display.h - Console output for Dots and Boxes.
 *
 * Every printf in the program lives in display.c, so the look of the
 * game can be changed without touching the rules or the game loop.
 */
#ifndef DISPLAY_H
#define DISPLAY_H

#include "board.h"

/* Mode selection and a clean exit before a game has started. */
void display_menu(void);
void display_invalid_choice(void);
void display_menu_closed(void);
void display_play_again(void);
void display_invalid_replay_choice(void);

/* Network setup and interrupted games (no winner is announced on failure). */
void display_network_host(unsigned short port);
void display_network_ip_prompt(void);
void display_network_error(void);
void display_network_connected(char local_player);
void display_network_wait(void);
void display_network_disconnected(void);
void display_network_invalid_move(void);

/* Announces the bot's move before the usual score and board update. */
void display_bot_move(Move move);

/* Prints the board in the format shown in the project sample run. */
void display_board(const Board *board);

/* Prints the score block surrounded by lines of asterisks. */
void display_scores(int score_a, int score_b);

/* Prints the "Player X's turn..." prompt. */
void display_turn_prompt(char player);

/* Prints the reason a move was rejected. */
void display_invalid_move(const char *reason);

/* Prints the final winner or tie announcement. */
void display_result(int score_a, int score_b);

/* Printed when standard input closes before the game is finished. */
void display_input_closed(void);

#endif /* DISPLAY_H */
