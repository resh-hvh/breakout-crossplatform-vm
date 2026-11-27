#ifndef BREAKOUT_CORE_H
#define BREAKOUT_CORE_H

#include "../vm/vm.h"

enum {
    CORE_TICK_MS = 50,
    CORE_INPUT_LEFT = 1u << VM_BUTTON_LEFT,
    CORE_INPUT_RIGHT = 1u << VM_BUTTON_RIGHT,
    CORE_INPUT_START = 1u << VM_BUTTON_START,
    CORE_INPUT_EXIT = 1u << VM_BUTTON_EXIT
};

typedef enum {
    CORE_FRAME_READY = 0,
    CORE_EXIT_REQUESTED,
    CORE_VM_ERROR
} CoreStatus;

typedef struct {
    Vm vm;
    uint8_t start_held;
} Core;

/* Загружает штатную игру и сбрасывает историю нажатия кнопки Start. */
VmStatus core_load_game(Core *core);

/* Бэкенд передаёт уровни кнопок один раз за логический тик CORE_TICK_MS.
 * Вызывать после core_load_game. При CORE_VM_ERROR причина хранится в vm.fault. */
CoreStatus core_tick(Core *core, uint8_t held_buttons);

/* Буфер принадлежит ядру. Следующий тик или загрузка могут его изменить. */
const VmScreen *core_screen(const Core *core);

#endif
