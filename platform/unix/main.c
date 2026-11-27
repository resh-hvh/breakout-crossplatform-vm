#define _POSIX_C_SOURCE 200809L

#include "../../src/core/core.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

enum {
    ESCAPE_IDLE_TICKS = 2,
    READ_BATCHES = 4
};

typedef enum {
    INPUT_PLAIN,
    INPUT_ESCAPE,
    INPUT_CSI,
    INPUT_SS3
} InputState;

typedef struct {
    InputState state;
    uint8_t idle_ticks;
} InputParser;

static volatile sig_atomic_t stop_requested;
static Core core;

static void stop_handler(int signal_number)
{
    (void)signal_number;
    stop_requested = 1;
}

static int install_signal_handlers(void)
{
    struct sigaction action = {0};

    action.sa_handler = stop_handler;
    if (sigemptyset(&action.sa_mask) < 0 ||
        sigaction(SIGINT, &action, NULL) < 0 ||
        sigaction(SIGTERM, &action, NULL) < 0 ||
        sigaction(SIGHUP, &action, NULL) < 0 ||
        sigaction(SIGQUIT, &action, NULL) < 0) {
        return -1;
    }
    return 0;
}

static uint8_t decode_key(InputParser *parser, unsigned char byte)
{
    if (byte == 0x1b) {
        uint8_t result = parser->state == INPUT_ESCAPE ? CORE_INPUT_EXIT : 0;
        parser->state = INPUT_ESCAPE;
        return result;
    }

    switch (parser->state) {
    case INPUT_ESCAPE:
        if (byte == '[' || byte == 'O') {
            parser->state = byte == '[' ? INPUT_CSI : INPUT_SS3;
            return 0;
        }
        parser->state = INPUT_PLAIN;
        return CORE_INPUT_EXIT;
    case INPUT_CSI:
    case INPUT_SS3:
        /* Параметры CSI, в том числе модификаторы стрелок, предшествуют финалу. */
        if (byte >= 0x20 && byte <= 0x3f) {
            return 0;
        }
        parser->state = INPUT_PLAIN;
        return byte == 'D' ? CORE_INPUT_LEFT : byte == 'C' ? CORE_INPUT_RIGHT : 0;
    case INPUT_PLAIN:
        switch (byte) {
        case 'a': case 'A': return CORE_INPUT_LEFT;
        case 'd': case 'D': return CORE_INPUT_RIGHT;
        case ' ': case '\r': case '\n': return CORE_INPUT_START;
        case 'q': case 'Q': case 0x03: return CORE_INPUT_EXIT;
        default: return 0;
        }
    }
    return 0;
}

static int read_buttons(InputParser *parser, uint8_t *buttons)
{
    int batch;
    int received = 0;

    *buttons = 0;
    for (batch = 0; batch < READ_BATCHES; ++batch) {
        unsigned char bytes[64];
        ssize_t count = read(STDIN_FILENO, bytes, sizeof bytes);
        ssize_t index;

        if (count < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                break;
            }
            return -1;
        }
        if (count == 0) {
            break;
        }
        received = 1;
        for (index = 0; index < count; ++index) {
            *buttons |= decode_key(parser, bytes[index]);
        }
    }

    if (received || parser->state == INPUT_PLAIN) {
        parser->idle_ticks = 0;
    } else if (++parser->idle_ticks >= ESCAPE_IDLE_TICKS) {
        /* Даём терминалу время дописать последовательность после Esc. */
        if (parser->state == INPUT_ESCAPE) {
            *buttons |= CORE_INPUT_EXIT;
        }
        parser->state = INPUT_PLAIN;
        parser->idle_ticks = 0;
    }
    return 0;
}

static int draw_screen(const VmScreen *screen)
{
    static const int ansi_from_vga[8] = {0, 4, 2, 6, 1, 5, 3, 7};
    int active_attr = -1;
    int y;

    for (y = 0; y < VM_SCREEN_HEIGHT; ++y) {
        int x;

        if (fprintf(stdout, "\033[%d;1H", y + 1) < 0) {
            return -1;
        }
        for (x = 0; x < VM_SCREEN_WIDTH; ++x) {
            int index = y * VM_SCREEN_WIDTH + x;
            int attr = screen->attrs[index];

            if (attr != active_attr) {
                int foreground = ((attr & 8) != 0 ? 90 : 30) + ansi_from_vga[attr & 7];
                int background = 40 + ansi_from_vga[(attr >> 4) & 7];

                if (fprintf(stdout, "\033[%d;%dm", foreground, background) < 0) {
                    return -1;
                }
                active_attr = attr;
            }
            if (fputc(screen->chars[index], stdout) == EOF) {
                return -1;
            }
        }
    }
    return fflush(stdout);
}

static int sleep_until(const struct timespec *deadline)
{
    while (!stop_requested) {
        struct timespec now;
        struct timespec remaining;

        if (clock_gettime(CLOCK_MONOTONIC, &now) < 0) {
            return -1;
        }
        remaining.tv_sec = deadline->tv_sec - now.tv_sec;
        remaining.tv_nsec = deadline->tv_nsec - now.tv_nsec;
        if (remaining.tv_nsec < 0) {
            --remaining.tv_sec;
            remaining.tv_nsec += 1000000000L;
        }
        if (remaining.tv_sec < 0 || (remaining.tv_sec == 0 && remaining.tv_nsec == 0)) {
            return 0;
        }
        if (nanosleep(&remaining, NULL) == 0) {
            return 0;
        }
        if (errno != EINTR) {
            return -1;
        }
    }
    return 0;
}

static const char *run_game(void)
{
    InputParser parser = {INPUT_PLAIN, 0};

    while (!stop_requested) {
        struct timespec deadline;
        uint8_t buttons;
        CoreStatus result;

        if (clock_gettime(CLOCK_MONOTONIC, &deadline) < 0) {
            return "Breakout: cannot read the monotonic clock";
        }
        deadline.tv_nsec += CORE_TICK_MS * 1000000L;
        if (deadline.tv_nsec >= 1000000000L) {
            ++deadline.tv_sec;
            deadline.tv_nsec -= 1000000000L;
        }
        if (read_buttons(&parser, &buttons) < 0) {
            return "Breakout: cannot read keyboard input";
        }
        if (stop_requested) {
            break;
        }

        result = core_tick(&core, buttons);
        if (result == CORE_EXIT_REQUESTED) {
            break;
        }
        if (result == CORE_VM_ERROR) {
            return "Breakout: VM stopped";
        }
        if (draw_screen(core_screen(&core)) < 0) {
            return "Breakout: cannot write to the terminal";
        }
        if (sleep_until(&deadline) < 0) {
            return "Breakout: cannot wait for the next tick";
        }
    }
    return NULL;
}

int main(void)
{
    struct termios saved;
    struct termios input;
    struct winsize size;
    const char *error;

    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        fputs("Breakout requires an interactive terminal.\n", stderr);
        return 1;
    }
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 &&
        ((size.ws_col != 0 && size.ws_col < VM_SCREEN_WIDTH) ||
         (size.ws_row != 0 && size.ws_row < VM_SCREEN_HEIGHT))) {
        fputs("Resize the terminal to at least 40 columns by 25 rows.\n", stderr);
        return 1;
    }
    if (core_load_game(&core) != VM_READY) {
        fprintf(stderr, "Breakout: cannot load bytecode (%d).\n", (int)core.vm.fault);
        return 1;
    }
    if (install_signal_handlers() < 0 || tcgetattr(STDIN_FILENO, &saved) < 0) {
        perror("Breakout: terminal initialization");
        return 1;
    }

    input = saved;
    input.c_lflag &= (tcflag_t)~(ICANON | ECHO | ISIG | IEXTEN);
    input.c_iflag &= (tcflag_t)~(IXON | ICRNL | INLCR | IGNCR);
    input.c_cc[VMIN] = 0;
    input.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &input) < 0) {
        perror("Breakout: terminal input mode");
        return 1;
    }

    if (fputs("\033[?1049h\033[?25l\033[0m\033[2J", stdout) == EOF || fflush(stdout) == EOF) {
        error = "Breakout: cannot write to the terminal";
    } else {
        error = run_game();
    }
    fputs("\033[0m\033[?25h\033[?1049l", stdout);
    fflush(stdout);
    if (tcsetattr(STDIN_FILENO, TCSANOW, &saved) < 0 && !stop_requested) {
        perror("Breakout: terminal restore");
        return 1;
    }
    if (error != NULL) {
        if (core.vm.fault != VM_READY) {
            fprintf(stderr, "%s (%d).\n", error, (int)core.vm.fault);
        } else {
            fprintf(stderr, "%s.\n", error);
        }
        return 1;
    }
    return 0;
}
