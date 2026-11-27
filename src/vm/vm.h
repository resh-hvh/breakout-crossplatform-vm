#ifndef BREAKOUT_VM_H
#define BREAKOUT_VM_H

#include <stddef.h>
#include <stdint.h>

enum {
    VM_CODE_MAX = 4096,
    VM_BITMAP_BYTES = VM_CODE_MAX / 8,
    VM_RAM_CELLS = 128,
    VM_DATA_CAPACITY = 32,
    VM_RETURN_CAPACITY = 16,
    VM_FRAME_BUDGET = 8192,
    VM_SCREEN_WIDTH = 40,
    VM_SCREEN_HEIGHT = 25,
    VM_SCREEN_CELLS = VM_SCREEN_WIDTH * VM_SCREEN_HEIGHT
};

typedef enum {
    VM_OP_YIELD = 0x00,
    VM_OP_PUSH = 0x01,
    VM_OP_LOAD = 0x02,
    VM_OP_STORE = 0x03,
    VM_OP_GET = 0x04,
    VM_OP_SET = 0x05,
    VM_OP_DUP = 0x06,
    VM_OP_DROP = 0x07,
    VM_OP_ADD = 0x08,
    VM_OP_SUB = 0x09,
    VM_OP_MUL = 0x0A,
    VM_OP_DIV = 0x0B,
    VM_OP_MOD = 0x0C,
    VM_OP_EQ = 0x0D,
    VM_OP_LT = 0x0E,
    VM_OP_GT = 0x0F,
    VM_OP_JMP = 0x10,
    VM_OP_JZ = 0x11,
    VM_OP_JNZ = 0x12,
    VM_OP_CALL = 0x13,
    VM_OP_RET = 0x14,
    VM_OP_BTN = 0x15,
    VM_OP_CLEAR = 0x16,
    VM_OP_PUT = 0x17,
    VM_OP_TEXT = 0x18
} VmOpcode;

typedef enum {
    VM_BUTTON_LEFT = 0,
    VM_BUTTON_RIGHT = 1,
    VM_BUTTON_START = 2,
    VM_BUTTON_EXIT = 3
} VmButton;

typedef enum {
    VM_READY = 0,
    VM_YIELDED,
    VM_ERR_PROGRAM,
    VM_ERR_OPCODE,
    VM_ERR_TRUNCATED,
    VM_ERR_ADDRESS,
    VM_ERR_RAM,
    VM_ERR_BUTTON,
    VM_ERR_SCREEN,
    VM_ERR_DATA_UNDERFLOW,
    VM_ERR_DATA_OVERFLOW,
    VM_ERR_RETURN_UNDERFLOW,
    VM_ERR_RETURN_OVERFLOW,
    VM_ERR_DIV_ZERO,
    VM_ERR_BUDGET
} VmStatus;

typedef struct {
    /* Обе плоскости идут построчно, от верхней левой ячейки. */
    uint8_t chars[VM_SCREEN_CELLS];
    uint8_t attrs[VM_SCREEN_CELLS];
} VmScreen;

typedef struct {
    const uint8_t *code;
    uint16_t code_size;
    uint16_t pc;
    uint8_t boundaries[VM_BITMAP_BYTES];
    int16_t ram[VM_RAM_CELLS];
    int16_t data_stack[VM_DATA_CAPACITY];
    uint16_t return_stack[VM_RETURN_CAPACITY];
    uint8_t data_depth;
    uint8_t return_depth;
    VmStatus fault;
    VmScreen screen;
} Vm;

/* Массив кода должен находиться вне Vm, оставаться доступным и неизменным
 * до следующей загрузки. Результат успешной загрузки — VM_READY. */
VmStatus vm_load(Vm *vm, const uint8_t *code, size_t size);

/* Вызывать после vm_load. В buttons номеру кнопки соответствует номер бита.
 * Успешный кадр возвращает VM_YIELDED. Ошибка хранится в fault до загрузки. */
VmStatus vm_run_frame(Vm *vm, uint8_t buttons);

#endif
