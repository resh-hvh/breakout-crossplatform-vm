#include "core/core.h"

/* Фаззер проверяет свойства и в оптимизированной сборке. */
#undef NDEBUG
#include <assert.h>

enum {
    GAME_PADDLE_X = 1,
    GAME_BALL_X = 2,
    GAME_BALL_Y = 3,
    GAME_LIVES = 6,
    GAME_SCORE = 7,
    GAME_REMAINING = 8,
    GAME_BRICKS = 32,
    GAME_BRICK_COUNT = 36,
    MAX_GAME_TICKS = 96
};

static int is_fault(VmStatus status)
{
    return status >= VM_ERR_PROGRAM && status <= VM_ERR_BUDGET;
}

static void check_vm_bounds(const Vm *vm)
{
    size_t i;

    assert(vm->code_size <= VM_CODE_MAX && vm->pc <= vm->code_size);
    assert(vm->data_depth <= VM_DATA_CAPACITY);
    assert(vm->return_depth <= VM_RETURN_CAPACITY);
    for (i = 0; i < VM_SCREEN_CELLS; ++i) {
        assert(vm->screen.chars[i] >= 0x20 && vm->screen.chars[i] <= 0x7e);
        assert(vm->screen.attrs[i] <= 127);
    }
}

static void check_program(const uint8_t *code, size_t size, uint8_t buttons)
{
    const uint32_t leading_guard = UINT32_C(0x13579bdf);
    const uint32_t trailing_guard = UINT32_C(0xfdb97531);
    struct {
        uint32_t before;
        Vm vm;
        uint32_t after;
    } guarded;
    VmStatus status;
    unsigned int frame;

    /* ASan проверяет выход за объекты, а свойства проверяют поля внутри ВМ. */
    guarded.before = leading_guard;
    guarded.after = trailing_guard;
    status = vm_load(&guarded.vm, code, size);
    check_vm_bounds(&guarded.vm);
    if (status == VM_READY) {
        assert(size > 0 && size <= VM_CODE_MAX && guarded.vm.code_size == size);
        for (frame = 0; frame < 4; ++frame) {
            status = vm_run_frame(&guarded.vm, buttons);
            check_vm_bounds(&guarded.vm);
            if (status != VM_YIELDED) {
                break;
            }
            assert(guarded.vm.fault == VM_READY);
            buttons >>= 1;
        }
    }
    if (status != VM_YIELDED) {
        uint16_t pc = guarded.vm.pc;

        assert(is_fault(status) && guarded.vm.fault == status);
        assert(vm_run_frame(&guarded.vm, (uint8_t)~buttons) == status);
        assert(guarded.vm.pc == pc);
    }
    assert(guarded.before == leading_guard && guarded.after == trailing_guard);
}

static void check_stack_instruction(const uint8_t *data, size_t size)
{
    static const uint8_t operations[] = {
        VM_OP_GET, VM_OP_SET, VM_OP_DUP, VM_OP_DROP, VM_OP_ADD, VM_OP_SUB,
        VM_OP_MUL, VM_OP_DIV, VM_OP_MOD, VM_OP_EQ, VM_OP_LT, VM_OP_GT,
        VM_OP_CLEAR, VM_OP_PUT, VM_OP_RET
    };
    uint8_t code[14];
    unsigned int words = size > 1 ? data[1] % 5u : 0u;
    size_t input = 2;
    size_t length = 0;
    unsigned int i;

    /* Структурно корректная программа проводит случайные слова до опкода. */
    for (i = 0; i < words; ++i) {
        code[length++] = VM_OP_PUSH;
        code[length++] = input < size ? data[input++] : 0;
        code[length++] = input < size ? data[input++] : 0;
    }
    code[length++] = operations[data[0] % sizeof operations];
    code[length++] = VM_OP_YIELD;
    check_program(code, length, 0);
}

static void check_game_frame(Core *core, uint8_t buttons)
{
    const int16_t *ram = core->vm.ram;
    const VmScreen *screen;
    int i;
    int remaining = 0;
    int score = 0;

    assert(core_tick(core, buttons) == CORE_FRAME_READY);
    assert(core->vm.data_depth == 0 && core->vm.return_depth == 0);
    assert(ram[GAME_PADDLE_X] >= 1 && ram[GAME_PADDLE_X] <= 32);
    assert(ram[GAME_BALL_X] >= 1 && ram[GAME_BALL_X] <= 38);
    assert(ram[GAME_BALL_Y] >= 3 && ram[GAME_BALL_Y] <= 21);
    assert(ram[GAME_LIVES] >= 0 && ram[GAME_LIVES] <= 3);

    screen = core_screen(core);
    assert(screen->chars[ram[GAME_BALL_Y] * VM_SCREEN_WIDTH + ram[GAME_BALL_X]] == 'o');
    for (i = 0; i < 7; ++i) {
        assert(screen->chars[22 * VM_SCREEN_WIDTH + ram[GAME_PADDLE_X] + i] == '=');
    }
    for (i = 0; i < GAME_BRICK_COUNT; ++i) {
        int intact = ram[GAME_BRICKS + i];

        assert(intact == 0 || intact == 1);
        remaining += intact;
        score += (1 - intact) * (40 - i / 9 * 10);
    }
    assert(ram[GAME_REMAINING] == remaining && ram[GAME_SCORE] == score);
}

static void check_game(const uint8_t *data, size_t size)
{
    Core core;
    size_t i;
    unsigned int elapsed = 0;

    assert(core_load_game(&core) == VM_READY);
    check_game_frame(&core, CORE_INPUT_START);
    check_game_frame(&core, 0);
    check_game_frame(&core, CORE_INPUT_START);
    for (i = 0; i < size && elapsed < MAX_GAME_TICKS; ++i) {
        uint8_t buttons = (uint8_t)(data[i] & (CORE_INPUT_LEFT | CORE_INPUT_RIGHT | CORE_INPUT_START));
        unsigned int duration = 1u + (data[i] >> 6);
        unsigned int tick;

        /* Старшие биты моделируют удержание кнопок от одного до четырёх тиков. */
        for (tick = 0; tick < duration && elapsed < MAX_GAME_TICKS; ++tick, ++elapsed) {
            check_game_frame(&core, buttons);
        }
    }
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size == 0) {
        check_program(data, 0, 0);
    } else if ((data[0] & 1u) != 0) {
        check_game(data + 1, size - 1);
    } else {
        check_program(data + 1, size - 1, (uint8_t)(data[0] >> 1));
        if (size > 1) {
            check_stack_instruction(data + 1, size - 1);
        }
    }
    return 0;
}
