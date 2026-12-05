/*
 * Tower of Hanoi - click-to-play console game in C
 *
 * Compile:  gcc hanoi.c -o hanoi
 * Run:      ./hanoi        (Windows: hanoi.exe)
 *
 * Play with the MOUSE:
 *   1. Click a rod (anywhere on its column) to lift its top disk.
 *   2. Click another rod to drop the disk there.
 *   Click the same rod again to put the disk back.
 * No mouse? Use the keyboard instead:
 *   LEFT / RIGHT arrows move the cursor between rods, ENTER or SPACE picks it,
 *   or press A / B / C directly.   R = restart,  Q = quit.
 *
 * Run it inside a real terminal (e.g. VS Code: Terminal > New Terminal), NOT
 * from the "Output" panel used by the Code Runner extension - that panel
 * cannot receive mouse clicks or key presses.
 *
 * Needs a terminal with ANSI colours and mouse support: Windows Terminal /
 * cmd / PowerShell on Windows 10+, macOS Terminal / iTerm2, and most Linux
 * terminals (GNOME Terminal, Konsole, xterm, ...). No extra libraries.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#include <termios.h>
#include <signal.h>
#endif

#define MAX_DISKS 8
#define MIN_DISKS 3
#define NUM_RODS  3

/* Start-screen buttons */
#define BTN_ROW  14
#define BTN_COL  4
#define BTN_STEP 7
#define BTN_W    5

typedef struct {
    int disks[MAX_DISKS];   /* disks[0] is the bottom, disks[count-1] is the top */
    int count;
} Rod;

#define KEY_LEFT  1000
#define KEY_RIGHT 1001
#define KEY_ENTER 1002

typedef enum { IN_CLICK, IN_KEY, IN_EOF } InputType;
typedef struct { InputType type; int x, y; int key; } Input;

static Rod rods[NUM_RODS];
static int numDisks;
static int selected = -1;        /* rod whose top disk is lifted, or -1 */
static int cursorRod = 0;        /* rod highlighted by the keyboard cursor */
static char message[160] = "";

/* 256-colour palette: one colour per disk size (1..8) */
static const int diskColor[MAX_DISKS + 1] = {0, 196, 208, 226, 46, 51, 27, 129, 201};
#define WOOD_COLOR 94

/* ======================= Terminal / input layer ======================= */

static int readByte(void);

/* Shared parser: understands SGR mouse reports, arrow keys and plain keys. */
static Input parseInput(void) {
    Input in = {IN_EOF, 0, 0, 0};
    fflush(stdout);
    while (1) {
        int c = readByte();
        if (c < 0) return in;
        if (c == 27) {                                   /* escape sequence */
            int c1 = readByte();
            if (c1 == 'O') {                             /* ESC O C / ESC O D */
                int c2 = readByte();
                if (c2 == 'C' || c2 == 'D') {
                    in.type = IN_KEY;
                    in.key = (c2 == 'C') ? KEY_RIGHT : KEY_LEFT;
                    return in;
                }
            } else if (c1 == '[') {
                int c2 = readByte();
                if (c2 == '<') {                         /* mouse: ESC [ < b ; x ; y M/m */
                    int vals[3] = {0, 0, 0}, idx = 0, fin = 0;
                    while ((c2 = readByte()) >= 0) {
                        if (isdigit(c2))     vals[idx] = vals[idx] * 10 + (c2 - '0');
                        else if (c2 == ';')  { if (idx < 2) idx++; }
                        else                 { fin = c2; break; }
                    }
                    if (fin == 'M' && vals[0] == 0) {    /* left button pressed */
                        in.type = IN_CLICK;
                        in.x = vals[1];
                        in.y = vals[2];
                        return in;
                    }
                } else {                                 /* other CSI: read to final byte */
                    int fin = c2;
                    while (fin >= 0 && !(fin >= 0x40 && fin <= 0x7E)) fin = readByte();
                    if (fin == 'C' || fin == 'D') {
                        in.type = IN_KEY;
                        in.key = (fin == 'C') ? KEY_RIGHT : KEY_LEFT;
                        return in;
                    }
                }
            }
            continue;
        }
        in.type = IN_KEY;
        in.key = (c == '\r' || c == '\n') ? KEY_ENTER : toupper(c);
        return in;
    }
}

#define MOUSE_ON  "\033[?1000h\033[?1006h\033[?25l"
#define MOUSE_OFF "\033[?1000l\033[?1006l\033[0m\033[?25h\n"

#ifdef _WIN32

static HANDLE hIn;
static DWORD oldInMode;
static int useVT = 0;           /* 1 = read VT sequences (works in VS Code, Windows Terminal) */

static void restoreTerminal(void) {
    printf(MOUSE_OFF);
    fflush(stdout);
    SetConsoleMode(hIn, oldInMode);
}

static void initTerminal(void) {
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD m = 0;
    hIn = GetStdHandle(STD_INPUT_HANDLE);
    if (!GetConsoleMode(hIn, &oldInMode)) {
        fprintf(stderr, "This game needs an interactive terminal "
                        "(run it in a real terminal, not an output panel).\n");
        exit(1);
    }
    if (GetConsoleMode(hOut, &m)) SetConsoleMode(hOut, m | 0x0004);   /* VT output */
    /* Preferred: virtual-terminal input (0x0200) so mouse arrives as SGR text */
    if (SetConsoleMode(hIn, 0x0200 | ENABLE_EXTENDED_FLAGS | ENABLE_PROCESSED_INPUT)) {
        useVT = 1;
    } else {
        SetConsoleMode(hIn, ENABLE_MOUSE_INPUT | ENABLE_EXTENDED_FLAGS | ENABLE_PROCESSED_INPUT);
    }
    printf(MOUSE_ON);
    fflush(stdout);
    atexit(restoreTerminal);
}

static int readByte(void) {
    unsigned char c;
    DWORD n = 0;
    if (!ReadFile(hIn, &c, 1, &n, NULL) || n == 0) return -1;
    return (int)c;
}

static Input getInput(void) {
    Input in = {IN_EOF, 0, 0, 0};
    INPUT_RECORD rec;
    DWORD cnt;
    if (useVT) return parseInput();
    fflush(stdout);
    while (1) {                       /* legacy console: native mouse records */
        if (!ReadConsoleInput(hIn, &rec, 1, &cnt)) return in;
        if (rec.EventType == KEY_EVENT && rec.Event.KeyEvent.bKeyDown) {
            WORD vk = rec.Event.KeyEvent.wVirtualKeyCode;
            char c = rec.Event.KeyEvent.uChar.AsciiChar;
            in.type = IN_KEY;
            if (vk == VK_LEFT)        { in.key = KEY_LEFT;  return in; }
            if (vk == VK_RIGHT)       { in.key = KEY_RIGHT; return in; }
            if (c == '\r')            { in.key = KEY_ENTER; return in; }
            if (c)                    { in.key = toupper((unsigned char)c); return in; }
        } else if (rec.EventType == MOUSE_EVENT) {
            MOUSE_EVENT_RECORD *m = &rec.Event.MouseEvent;
            if (m->dwEventFlags == 0 && (m->dwButtonState & FROM_LEFT_1ST_BUTTON_PRESSED)) {
                CONSOLE_SCREEN_BUFFER_INFO csbi;
                int top = 0;
                if (GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &csbi))
                    top = csbi.srWindow.Top;
                in.type = IN_CLICK;
                in.x = m->dwMousePosition.X + 1;
                in.y = m->dwMousePosition.Y - top + 1;
                return in;
            }
        }
    }
}

#else  /* macOS / Linux */

static struct termios oldTerm;
static int termSaved = 0;

static void restoreTerminal(void) {
    static const char seq[] = MOUSE_OFF;
    if (!termSaved) return;
    fflush(stdout);
    if (write(STDOUT_FILENO, seq, sizeof seq - 1) < 0) { /* ignore */ }
    tcsetattr(STDIN_FILENO, TCSADRAIN, &oldTerm);
    termSaved = 0;
}

static void onSignal(int sig) {
    (void)sig;
    restoreTerminal();
    _exit(0);
}

static void initTerminal(void) {
    struct termios raw;
    if (!isatty(STDIN_FILENO)) {
        fprintf(stderr, "This game needs an interactive terminal "
                        "(run it in a real terminal, not an output panel).\n");
        exit(1);
    }
    tcgetattr(STDIN_FILENO, &oldTerm);
    termSaved = 1;
    raw = oldTerm;
    raw.c_lflag &= ~(tcflag_t)(ICANON | ECHO);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
    atexit(restoreTerminal);
    signal(SIGINT, onSignal);
    signal(SIGTERM, onSignal);
    printf(MOUSE_ON);
    fflush(stdout);
}

static int readByte(void) {
    unsigned char c;
    ssize_t r = read(STDIN_FILENO, &c, 1);
    return (r <= 0) ? -1 : (int)c;
}

static Input getInput(void) { return parseInput(); }

#endif

/* ======================= Drawing ======================= */

static void clearScreen(void) { printf("\033[H\033[J"); }
static void resetColor(void)  { printf("\033[0m"); }
static void bg(int color)     { printf("\033[48;5;%dm", color); }

static void spaces(int n) {
    for (int i = 0; i < n; i++) putchar(' ');
}

static int slotWidth(void) { return 2 * numDisks + 3; }

/* Row layout (1-based): 1 header, 2 blank, 3..n+3 tower levels (top row is the
 * "hand" row where a lifted disk floats), n+4 base, n+5 labels. */
static void drawBoard(void) {
    int slot = slotWidth();

    printf("\n");
    for (int level = numDisks; level >= 0; level--) {
        for (int r = 0; r < NUM_RODS; r++) {
            int size = 0;
            if (level == numDisks) {
                if (selected == r) size = rods[r].disks[rods[r].count - 1];
            } else if (level < rods[r].count) {
                if (!(selected == r && level == rods[r].count - 1))
                    size = rods[r].disks[level];
            }
            int pad = (slot - (2 * size + 1)) / 2;

            spaces(pad);
            if (size > 0) {
                bg(diskColor[size]);
                printf("\033[30m");
                spaces(size);
                printf("%d", size);
                spaces(size);
                resetColor();
            } else {
                bg(WOOD_COLOR);
                putchar(' ');
                resetColor();
            }
            spaces(slot - pad - (2 * size + 1));
        }
        printf("\n");
    }

    for (int r = 0; r < NUM_RODS; r++) {
        bg(WOOD_COLOR);
        spaces(slot);
        resetColor();
    }
    printf("\n");

    for (int r = 0; r < NUM_RODS; r++) {
        spaces(slot / 2);
        if (selected == r)        printf("\033[43;30m%c\033[0m", 'A' + r);  /* lifted */
        else if (cursorRod == r)  printf("\033[7m%c\033[0m", 'A' + r);      /* cursor */
        else                      printf("\033[1m%c\033[0m", 'A' + r);
        spaces(slot - slot / 2 - 1);
    }
    printf("\n\n");
}

static void drawScreen(int moves, int minMoves) {
    clearScreen();
    printf("TOWER OF HANOI   |   Disks: %d   Moves: %d   Minimum: %d\n",
           numDisks, moves, minMoves);
    drawBoard();
    if (message[0]) printf("%s\n", message);
    printf("\n\033[2mClick a rod to lift its top disk, then click a rod to drop it.\n"
           "No mouse? Use LEFT/RIGHT + ENTER, or A/B/C.   R restart   Q quit\033[0m\n");
}

/* ======================= Game logic ======================= */

static void initGame(int n) {
    numDisks = n;
    selected = -1;
    cursorRod = 0;
    for (int r = 0; r < NUM_RODS; r++) rods[r].count = 0;
    for (int size = n; size >= 1; size--)
        rods[0].disks[rods[0].count++] = size;
}

static int moveDisk(int from, int to) {
    int disk = rods[from].disks[rods[from].count - 1];
    if (rods[to].count > 0) {
        int top = rods[to].disks[rods[to].count - 1];
        if (disk > top) {
            snprintf(message, sizeof message,
                     "Illegal! A larger disk (%d) can't go on a smaller disk (%d).",
                     disk, top);
            return 0;
        }
    }
    rods[from].count--;
    rods[to].disks[rods[to].count++] = disk;
    snprintf(message, sizeof message, "Moved disk %d from %c to %c.",
             disk, 'A' + from, 'A' + to);
    return 1;
}

static int hasWon(void) { return rods[2].count == numDisks; }

/* Which rod does this click/key refer to? -1 if none. */
static int rodFromInput(Input in) {
    if (in.type == IN_KEY) {
        if (in.key >= 'A' && in.key <= 'C') { cursorRod = in.key - 'A'; return cursorRod; }
        if (in.key == KEY_LEFT)  { cursorRod = (cursorRod + NUM_RODS - 1) % NUM_RODS; return -1; }
        if (in.key == KEY_RIGHT) { cursorRod = (cursorRod + 1) % NUM_RODS; return -1; }
        if (in.key == KEY_ENTER || in.key == ' ') return cursorRod;
        return -1;
    }
    if (in.type == IN_CLICK) {
        int slot = slotWidth();
        if (in.y < 2 || in.y > numDisks + 6) return -1;
        if (in.x < 1 || in.x > slot * NUM_RODS) return -1;
        cursorRod = (in.x - 1) / slot;
        return cursorRod;
    }
    return -1;
}

/* ======================= Screens ======================= */

/* Returns number of disks, or -1 to quit. */
static int chooseDisks(void) {
    clearScreen();
    printf("=====================================\n");
    printf("          TOWER OF HANOI\n");
    printf("=====================================\n");
    printf("Goal: move the whole stack from rod A to rod C,\n");
    printf("keeping the same cone-like order.\n\n");
    printf("Rules:\n");
    printf("  1. Move one disk at a time.\n");
    printf("  2. Only the top disk of a rod can be moved.\n");
    printf("  3. A larger disk can never sit on a smaller disk.\n\n");
    printf("Click the number of disks to start (or press %d-%d, Q to quit):\n",
           MIN_DISKS, MAX_DISKS);

    for (int n = MIN_DISKS; n <= MAX_DISKS; n++) {
        printf("\033[%d;%dH", BTN_ROW, BTN_COL + (n - MIN_DISKS) * BTN_STEP);
        bg(diskColor[n]);
        printf("\033[30m  %d  ", n);
        resetColor();
    }
    printf("\033[%d;1H", BTN_ROW + 2);

    while (1) {
        Input in = getInput();
        if (in.type == IN_EOF) return -1;
        if (in.type == IN_KEY) {
            if (in.key == 'Q') return -1;
            if (in.key >= '0' + MIN_DISKS && in.key <= '0' + MAX_DISKS)
                return in.key - '0';
        } else if (in.type == IN_CLICK && in.y == BTN_ROW && in.x >= BTN_COL) {
            int idx = (in.x - BTN_COL) / BTN_STEP;
            int off = (in.x - BTN_COL) % BTN_STEP;
            if (off < BTN_W && idx <= MAX_DISKS - MIN_DISKS) return MIN_DISKS + idx;
        }
    }
}

/* Returns 1 if the puzzle was solved, 0 if the player quit. */
static int playGame(int n) {
    int moves = 0;
    int minMoves = (1 << n) - 1;

    initGame(n);
    message[0] = '\0';

    while (!hasWon()) {
        drawScreen(moves, minMoves);
        Input in = getInput();
        if (in.type == IN_EOF) return 0;
        if (in.type == IN_KEY && in.key == 'Q') return 0;
        if (in.type == IN_KEY && in.key == 'R') {
            initGame(n);
            moves = 0;
            snprintf(message, sizeof message, "Game restarted.");
            continue;
        }

        int rod = rodFromInput(in);
        if (rod < 0) continue;

        if (selected < 0) {
            if (rods[rod].count == 0) {
                snprintf(message, sizeof message,
                         "Rod %c is empty - there is no disk to lift.", 'A' + rod);
            } else {
                selected = rod;
                snprintf(message, sizeof message,
                         "Lifted disk %d from rod %c. Now click where to drop it.",
                         rods[rod].disks[rods[rod].count - 1], 'A' + rod);
            }
        } else if (selected == rod) {
            selected = -1;
            snprintf(message, sizeof message, "Put the disk back. Pick a rod.");
        } else {
            if (moveDisk(selected, rod)) moves++;
            selected = -1;
        }
    }

    message[0] = '\0';
    drawScreen(moves, minMoves);
    printf("\n*** YOU WIN! ***\n");
    printf("You solved it in %d moves (minimum: %d).\n", moves, minMoves);
    if (moves == minMoves) printf("Perfect game!\n");
    return 1;
}

static int askPlayAgain(void) {
    printf("\nClick anywhere or press Y to play again, N or Q to quit.\n");
    while (1) {
        Input in = getInput();
        if (in.type == IN_EOF) return 0;
        if (in.type == IN_CLICK) return 1;
        if (in.key == 'Y') return 1;
        if (in.key == 'N' || in.key == 'Q') return 0;
    }
}

/* ======================= Main ======================= */

int main(void) {
    initTerminal();

    while (1) {
        int n = chooseDisks();
        if (n < 0) break;
        if (!playGame(n)) break;
        if (!askPlayAgain()) break;
    }

    printf("\nThanks for playing!");
    return 0;
}
