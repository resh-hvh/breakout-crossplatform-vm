#include "../../src/core/core.h"

#include <bios.h>
#include <i86.h>

enum {
    VIDEO_INTERRUPT = 0x10,
    COLOR_TEXT_40X25 = 0x01,
    BIOS_DATA_SEGMENT = 0x0040,
    BIOS_TIMER_OFFSET = 0x006C,
    KEYBOARD_LIMIT = 32
};

typedef struct {
    uint8_t mode;
    uint8_t page;
    uint8_t cursor_start;
    uint8_t cursor_end;
    uint8_t cursor_row;
    uint8_t cursor_column;
} VideoState;

static Core core;

static void call_video_bios(union REGS *registers)
{
    union REGS result;
    int86(VIDEO_INTERRUPT, registers, &result);
    *registers = result;
}

static void enter_game_mode(VideoState *previous)
{
    union REGS registers = {0};

    registers.h.ah = 0x0F;
    call_video_bios(&registers);
    previous->mode = (uint8_t)(registers.h.al & 0x7Fu);
    previous->page = registers.h.bh;

    registers.h.ah = 0x03;
    registers.h.bh = previous->page;
    call_video_bios(&registers);
    previous->cursor_start = registers.h.ch;
    previous->cursor_end = registers.h.cl;
    previous->cursor_row = registers.h.dh;
    previous->cursor_column = registers.h.dl;

    registers.h.ah = 0x00;
    registers.h.al = COLOR_TEXT_40X25;
    call_video_bios(&registers);

    registers.h.ah = 0x01;
    registers.h.ch = 0x20;
    registers.h.cl = 0;
    call_video_bios(&registers);
}

static void restore_video_mode(const VideoState *previous)
{
    union REGS registers = {0};

    registers.h.ah = 0x00;
    registers.h.al = previous->mode;
    call_video_bios(&registers);

    registers.h.ah = 0x05;
    registers.h.al = previous->page;
    call_video_bios(&registers);

    registers.h.ah = 0x01;
    registers.h.ch = previous->cursor_start;
    registers.h.cl = previous->cursor_end;
    call_video_bios(&registers);

    registers.h.ah = 0x02;
    registers.h.bh = previous->page;
    registers.h.dh = previous->cursor_row;
    registers.h.dl = previous->cursor_column;
    call_video_bios(&registers);
}

static uint8_t read_buttons(void)
{
    uint8_t buttons = 0;
    unsigned int count;

    for (count = 0; count < KEYBOARD_LIMIT; ++count) {
        uint16_t key;
        uint8_t character;
        uint8_t scan;

        if (_bios_keybrd(_KEYBRD_READY) == 0) {
            break;
        }
        key = _bios_keybrd(_KEYBRD_READ);
        character = (uint8_t)key;
        scan = (uint8_t)(key >> 8);

        switch (character) {
        case 'a': case 'A': buttons |= CORE_INPUT_LEFT; break;
        case 'd': case 'D': buttons |= CORE_INPUT_RIGHT; break;
        case ' ': case '\r': buttons |= CORE_INPUT_START; break;
        case 'q': case 'Q': case 0x1B: case 0x03: return CORE_INPUT_EXIT;
        case 0: case 0xE0:
            if (scan == 0x4B) {
                buttons |= CORE_INPUT_LEFT;
            } else if (scan == 0x4D) {
                buttons |= CORE_INPUT_RIGHT;
            }
            break;
        default: break;
        }
    }
    return buttons;
}

static void draw_screen(const VmScreen *screen, volatile uint16_t __far *video)
{
    uint16_t index;

    for (index = 0; index < VM_SCREEN_CELLS; ++index) {
        video[index] = (uint16_t)(((uint16_t)screen->attrs[index] << 8) | screen->chars[index]);
    }
}

int main(void)
{
    volatile uint16_t __far *video = MK_FP(0xB800u, 0);
    const volatile uint16_t __far *timer = MK_FP(BIOS_DATA_SEGMENT, BIOS_TIMER_OFFSET);
    VideoState previous;
    CoreStatus result;

    if (core_load_game(&core) != VM_READY) {
        return 1;
    }
    enter_game_mode(&previous);

    for (;;) {
        uint16_t start = *timer;

        result = core_tick(&core, read_buttons());
        if (result != CORE_FRAME_READY) {
            break;
        }
        draw_screen(core_screen(&core), video);

        /* Младшее слово счётчика BIOS меняется примерно каждые 54,9 мс. */
        while (*timer == start) {
        }
    }

    restore_video_mode(&previous);
    return result == CORE_EXIT_REQUESTED ? 0 : 1;
}
