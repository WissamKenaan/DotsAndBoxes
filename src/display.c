/*
 * display.c - Console output for Dots and Boxes.
 *
 * Board layout (matches the project sample run):
 *
 *     0 1 2 3 4 5        <- column numbers
 *   0 .-.-. . . .        <- dot row: '-' between dots = horizontal line
 *     |A| |              <- gap row: '|' under a dot = vertical line,
 *   1 .-.-. . . .           letter between bars = owner of the box
 */
#include <stdio.h>
#include "display.h"

#define SEPARATOR_LENGTH 80

void display_menu(void)
{
    printf("Dots and Boxes\n"
           "1) Two players\n"
           "2) Play against the bot\n"
           "3) Host a network game\n"
           "4) Join a network game\n"
           "Choose 1, 2, 3 or 4:\n");
    fflush(stdout);
}

void display_invalid_choice(void)
{
    printf("Invalid choice. Enter 1, 2, 3 or 4.\n");
}

void display_network_host(unsigned short port)
{
    printf("Waiting for an opponent on port %u...\n", (unsigned int)port);
    fflush(stdout);
}

void display_network_ip_prompt(void)
{
    printf("Enter the host IPv4 address:\n");
    fflush(stdout);
}

void display_network_error(void)
{
    printf("Could not start the network game. Check the IPv4 address and port. Returning to the menu.\n");
    fflush(stdout);
}

void display_network_connected(char local_player)
{
    printf("Connected. You are Player %c.\n", local_player);
    fflush(stdout);
}

void display_network_wait(void)
{
    printf("Waiting for the opponent's move...\n");
    fflush(stdout);
}

void display_network_disconnected(void)
{
    printf("Opponent disconnected. Game ended before completion.\n");
    fflush(stdout);
}

void display_network_invalid_move(void)
{
    printf("Opponent sent an invalid move. Game ended before completion.\n");
    fflush(stdout);
}

void display_menu_closed(void)
{
    printf("\nInput closed at the menu. Exiting.\n");
    fflush(stdout);
}

void display_play_again(void)
{
    printf("\nPlay again? Press Enter or Y to return to the menu, or N to exit:\n");
    fflush(stdout);
}

void display_invalid_replay_choice(void)
{
    printf("Invalid choice. Press Enter, Y or N.\n");
}

void display_bot_move(Move move)
{
    printf("Bot (Player B) plays: %d %d %d %d\n",
           move.r1, move.c1, move.r2, move.c2);
    fflush(stdout);
}

static void print_separator(void)
{
    int i;
    for (i = 0; i < SEPARATOR_LENGTH; i++) {
        putchar('*');
    }
    putchar('\n');
}

/* Prints one row of dots with any horizontal lines between them. */
static void print_dot_row(const Board *board, int row)
{
    int c;

    printf("%d ", row);
    for (c = 0; c < DOT_COLS; c++) {
        putchar('.');
        if (c < DOT_COLS - 1) {
            putchar(board->horizontal[row][c] ? '-' : ' ');
        }
    }
    putchar('\n');
}

/* Prints the row between dot rows `row` and `row + 1`: vertical lines
 * and the initials of the owners of the boxes in that row. */
static void print_gap_row(const Board *board, int row)
{
    int c;

    printf("  ");
    for (c = 0; c < DOT_COLS; c++) {
        putchar(board->vertical[row][c] ? '|' : ' ');
        if (c < BOX_COLS) {
            putchar(board->owner[row][c]);
        }
    }
    putchar('\n');
}

void display_board(const Board *board)
{
    int r;
    int c;

    printf("  ");
    for (c = 0; c < DOT_COLS; c++) {
        printf("%d", c);
        if (c < DOT_COLS - 1) {
            putchar(' ');
        }
    }
    putchar('\n');

    for (r = 0; r < DOT_ROWS; r++) {
        print_dot_row(board, r);
        if (r < DOT_ROWS - 1) {
            print_gap_row(board, r);
        }
    }
}

void display_scores(int score_a, int score_b)
{
    print_separator();
    printf("Player A score: %d\n", score_a);
    printf("Player B score: %d\n", score_b);
    print_separator();
}

void display_turn_prompt(char player)
{
    printf("Player %c's turn. Enter the row and column of the first dot "
           "(e.g., A0 -> 0 0) and second dot:\n", player);
    fflush(stdout);
}

void display_invalid_move(const char *reason)
{
    printf("Invalid move: %s Please try again.\n", reason);
}

void display_result(int score_a, int score_b)
{
    printf("Game over! Final score: A = %d, B = %d\n", score_a, score_b);
    if (score_a > score_b) {
        printf("Player A wins!\n");
    } else if (score_b > score_a) {
        printf("Player B wins!\n");
    } else {
        printf("It's a tie!\n");
    }
    fflush(stdout);
}

void display_input_closed(void)
{
    printf("\nInput closed before the game finished. Exiting.\n");
    fflush(stdout);
}
