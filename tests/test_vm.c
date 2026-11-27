#include "core/core.h"

/* Проверки должны выполняться и при сборке Release. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define COUNT(array) (sizeof(array) / sizeof((array)[0]))
#define WORD(value) (uint8_t)((uint16_t)(value) & 0xffu), (uint8_t)((uint16_t)(value) >> 8)
#define PUSH(value) VM_OP_PUSH, WORD(value)

/* Адреса и состояния штатного сценария описаны в docs/vm.md. */
enum {
    STATE = 0, PADDLE_X, BALL_X, BALL_Y, DX, DY, LIVES, SCORE, REMAINING,
    BRICK_BASE = 32, BRICK_COUNT = 36, BOTTOM_LEFT_BRICK = 59,
    TITLE = 0, SERVE, PLAY, WON, LOST
};

static void expect_load_error(const uint8_t *code, size_t size, VmStatus status)
{
    Vm vm;

    assert(vm_load(&vm, code, size) == status);
    assert(vm.fault == status && vm.pc == 0);
    assert(vm_run_frame(&vm, 0) == status);
}

static void expect_unchanged(const Vm *before, const Vm *after)
{
    assert(before->pc == after->pc);
    assert(before->data_depth == after->data_depth);
    assert(before->return_depth == after->return_depth);
    assert(memcmp(before->data_stack, after->data_stack, sizeof before->data_stack) == 0);
    assert(memcmp(before->return_stack, after->return_stack, sizeof before->return_stack) == 0);
    assert(memcmp(before->ram, after->ram, sizeof before->ram) == 0);
    assert(memcmp(before->screen.chars, after->screen.chars, sizeof before->screen.chars) == 0);
    assert(memcmp(before->screen.attrs, after->screen.attrs, sizeof before->screen.attrs) == 0);
}

static void expect_fault_after_yield(const uint8_t *code, size_t size, VmStatus status)
{
    Vm vm;
    Vm before;

    assert(vm_load(&vm, code, size) == VM_READY);
    assert(vm_run_frame(&vm, 0) == VM_YIELDED);
    before = vm;
    assert(vm_run_frame(&vm, 0) == status && vm.fault == status);
    expect_unchanged(&before, &vm);
    assert(vm_run_frame(&vm, 0xff) == status);
    expect_unchanged(&before, &vm);
}

static void test_validation(void)
{
    const uint8_t unknown[] = {VM_OP_YIELD, 0xff};
    const uint8_t short_operand[] = {VM_OP_PUSH, 0};
    const uint8_t bad_jump[] = {VM_OP_JMP, WORD(0xffffu)};
    const uint8_t operand_target[] = {VM_OP_JZ, WORD(1), VM_OP_YIELD};
    const uint8_t glyph_target[] = {VM_OP_JMP, WORD(8), VM_OP_TEXT, 0, 0, 7, 1, 'A'};
    const uint8_t no_return_address[] = {VM_OP_CALL, WORD(0)};
    const uint8_t bad_load[] = {VM_OP_LOAD, VM_RAM_CELLS};
    const uint8_t bad_store[] = {VM_OP_STORE, VM_RAM_CELLS};
    const uint8_t bad_button[] = {VM_OP_BTN, 4};
    const uint8_t short_text_header[] = {VM_OP_TEXT, 0, 0, 7};
    const uint8_t short_text[] = {VM_OP_TEXT, 0, 0, 7, 2, 'A'};
    const uint8_t bad_texts[][7] = {
        {VM_OP_TEXT, 0, 0, 7, 0, VM_OP_YIELD, VM_OP_YIELD},
        {VM_OP_TEXT, 39, 0, 7, 2, 'A', 'B'},
        {VM_OP_TEXT, 0, 25, 7, 2, 'A', 'B'},
        {VM_OP_TEXT, 0, 0, 128, 2, 'A', 'B'},
        {VM_OP_TEXT, 0, 0, 7, 2, 'A', 0x1f}
    };
    uint8_t full[VM_CODE_MAX + 1] = {VM_OP_JMP, WORD(VM_CODE_MAX - 1)};
    Vm vm;
    size_t i;

    expect_load_error(NULL, 1, VM_ERR_PROGRAM);
    expect_load_error(full, 0, VM_ERR_PROGRAM);
    expect_load_error(full, sizeof full, VM_ERR_PROGRAM);
    expect_load_error(unknown, sizeof unknown, VM_ERR_OPCODE);
    expect_load_error(short_operand, sizeof short_operand, VM_ERR_TRUNCATED);
    expect_load_error(bad_jump, sizeof bad_jump, VM_ERR_ADDRESS);
    expect_load_error(operand_target, sizeof operand_target, VM_ERR_ADDRESS);
    expect_load_error(glyph_target, sizeof glyph_target, VM_ERR_ADDRESS);
    expect_load_error(no_return_address, sizeof no_return_address, VM_ERR_ADDRESS);
    expect_load_error(bad_load, sizeof bad_load, VM_ERR_RAM);
    expect_load_error(bad_store, sizeof bad_store, VM_ERR_RAM);
    expect_load_error(bad_button, sizeof bad_button, VM_ERR_BUTTON);
    expect_load_error(short_text_header, sizeof short_text_header, VM_ERR_TRUNCATED);
    expect_load_error(short_text, sizeof short_text, VM_ERR_TRUNCATED);
    for (i = 0; i < COUNT(bad_texts); ++i) {
        expect_load_error(bad_texts[i], sizeof bad_texts[i], VM_ERR_SCREEN);
    }

    assert(vm_load(&vm, full, VM_CODE_MAX) == VM_READY);
    assert(sizeof vm.boundaries == 512);
    assert(vm.boundaries[0] == 0xf9 && vm.boundaries[VM_BITMAP_BYTES - 1] == 0xff);
    assert(vm_run_frame(&vm, 0) == VM_YIELDED && vm.pc == VM_CODE_MAX);
    assert(vm_run_frame(&vm, 0) == VM_ERR_ADDRESS && vm.pc == VM_CODE_MAX);
}

static void test_data_opcodes(void)
{
    const uint8_t code[] = {
        VM_OP_PUSH, 0x34, 0x12, VM_OP_DUP, VM_OP_STORE, 127,
        PUSH(127), VM_OP_GET, PUSH(0), VM_OP_LOAD, 127, VM_OP_SET,
        VM_OP_DROP, VM_OP_YIELD, VM_OP_LOAD, 0, VM_OP_YIELD
    };
    Vm vm;

    assert(vm_load(&vm, code, sizeof code) == VM_READY);
    assert(vm_run_frame(&vm, 0) == VM_YIELDED);
    assert(vm.data_depth == 1 && vm.data_stack[0] == 0x1234);
    assert(vm.ram[0] == 0x1234 && vm.ram[127] == 0x1234);
    assert(vm_run_frame(&vm, 0) == VM_YIELDED);
    assert(vm.data_depth == 2 && vm.data_stack[1] == 0x1234);
}

static void test_arithmetic_opcodes(void)
{
    const struct {
        uint8_t opcode;
        int16_t left;
        int16_t right;
        int16_t result;
    } cases[] = {
        {VM_OP_ADD, -13, 4, -9}, {VM_OP_ADD, INT16_MAX, 1, INT16_MIN},
        {VM_OP_SUB, -13, 4, -17}, {VM_OP_SUB, INT16_MIN, 1, INT16_MAX},
        {VM_OP_MUL, 1000, -3, -3000}, {VM_OP_MUL, INT16_MIN, INT16_MIN, 0},
        {VM_OP_DIV, -7, 3, -2}, {VM_OP_DIV, 7, -3, -2},
        {VM_OP_DIV, INT16_MIN, -1, INT16_MIN},
        {VM_OP_MOD, -7, 3, -1}, {VM_OP_MOD, 7, -3, 1},
        {VM_OP_MOD, INT16_MIN, -1, 0},
        {VM_OP_EQ, -1, -1, 1}, {VM_OP_EQ, -1, 1, 0},
        {VM_OP_LT, -1, 1, 1}, {VM_OP_LT, 1, -1, 0},
        {VM_OP_GT, 1, -1, 1}, {VM_OP_GT, -1, 1, 0}
    };
    size_t i;

    for (i = 0; i < COUNT(cases); ++i) {
        const uint8_t code[] = {PUSH(cases[i].left), PUSH(cases[i].right), cases[i].opcode, VM_OP_YIELD};
        Vm vm;

        assert(vm_load(&vm, code, sizeof code) == VM_READY);
        assert(vm_run_frame(&vm, 0) == VM_YIELDED);
        assert(vm.data_depth == 1 && vm.data_stack[0] == cases[i].result);
    }
}

static void test_control_and_buttons(void)
{
    const uint8_t subroutine[] = {
        VM_OP_CALL, WORD(7), VM_OP_JMP, WORD(12), VM_OP_DROP,
        PUSH(42), VM_OP_YIELD, VM_OP_RET,
        VM_OP_YIELD
    };
    const uint8_t branch_ops[] = {VM_OP_JZ, VM_OP_JNZ};
    Vm vm;
    size_t i;
    uint8_t button;

    assert(vm_load(&vm, subroutine, sizeof subroutine) == VM_READY);
    assert(vm_run_frame(&vm, 0) == VM_YIELDED && vm.pc == 11);
    assert(vm.return_depth == 1 && vm.return_stack[0] == 3);
    assert(vm.data_depth == 1 && vm.data_stack[0] == 42);
    assert(vm_run_frame(&vm, 0) == VM_YIELDED && vm.pc == sizeof subroutine);
    assert(vm.return_depth == 0 && vm.data_depth == 1 && vm.data_stack[0] == 42);

    for (i = 0; i < COUNT(branch_ops); ++i) {
        const uint8_t code[] = {
            VM_OP_BTN, VM_BUTTON_START, branch_ops[i], WORD(6), VM_OP_YIELD,
            PUSH(31), VM_OP_YIELD
        };
        uint8_t pressed;

        for (pressed = 0; pressed <= 1; ++pressed) {
            int taken = (pressed != 0) == (branch_ops[i] == VM_OP_JNZ);

            assert(vm_load(&vm, code, sizeof code) == VM_READY);
            assert(vm_run_frame(&vm, (uint8_t)(pressed << VM_BUTTON_START)) == VM_YIELDED);
            assert(vm.pc == (taken ? sizeof code : 6));
            assert(vm.data_depth == taken);
            if (taken) {
                assert(vm.data_stack[0] == 31);
            }
        }
    }

    for (button = VM_BUTTON_LEFT; button <= VM_BUTTON_EXIT; ++button) {
        const uint8_t code[] = {VM_OP_BTN, button, VM_OP_YIELD};
        uint8_t mask = (uint8_t)(1u << button);

        assert(vm_load(&vm, code, sizeof code) == VM_READY);
        assert(vm_run_frame(&vm, mask) == VM_YIELDED && vm.data_stack[0] == 1);
        assert(vm_load(&vm, code, sizeof code) == VM_READY);
        assert(vm_run_frame(&vm, (uint8_t)~mask) == VM_YIELDED && vm.data_stack[0] == 0);
    }
}

static void test_screen_opcodes(void)
{
    const uint8_t code[] = {
        PUSH(0x57), VM_OP_CLEAR, PUSH(39), PUSH(24), PUSH('Z'), PUSH(127), VM_OP_PUT,
        VM_OP_TEXT, 36, 23, 31, 4, 'A', 'B', 'C', 'D', VM_OP_YIELD
    };
    Vm vm;
    size_t i;

    assert(vm_load(&vm, code, sizeof code) == VM_READY);
    assert(vm_run_frame(&vm, 0) == VM_YIELDED && vm.data_depth == 0);
    assert(vm.screen.chars[0] == ' ' && vm.screen.attrs[0] == 0x57);
    assert(vm.screen.chars[999] == 'Z' && vm.screen.attrs[999] == 127);
    assert(memcmp(vm.screen.chars + 23 * VM_SCREEN_WIDTH + 36, "ABCD", 4) == 0);
    for (i = 956; i <= 959; ++i) {
        assert(vm.screen.attrs[i] == 31);
    }

    assert(vm_run_frame(&vm, 0) == VM_ERR_ADDRESS);
    assert(vm_load(&vm, code, sizeof code) == VM_READY);
    assert(vm.fault == VM_READY && vm.pc == 0 && vm.data_depth == 0 && vm.return_depth == 0);
    for (i = 0; i < VM_SCREEN_CELLS; ++i) {
        assert(vm.screen.chars[i] == ' ' && vm.screen.attrs[i] == 7);
    }
}

static void test_runtime_faults(void)
{
    const uint8_t underflow[][4] = {
        {VM_OP_YIELD, VM_OP_STORE, 0}, {VM_OP_YIELD, VM_OP_GET},
        {VM_OP_YIELD, VM_OP_SET}, {VM_OP_YIELD, VM_OP_DUP}, {VM_OP_YIELD, VM_OP_DROP},
        {VM_OP_YIELD, VM_OP_JZ, WORD(0)}, {VM_OP_YIELD, VM_OP_JNZ, WORD(0)},
        {VM_OP_YIELD, VM_OP_CLEAR}, {VM_OP_YIELD, VM_OP_PUT}
    };
    const uint8_t ret_underflow[] = {VM_OP_YIELD, VM_OP_RET};
    const uint8_t bad_get[] = {PUSH(-1), VM_OP_YIELD, VM_OP_GET};
    const uint8_t bad_set[] = {PUSH(128), PUSH(9), VM_OP_YIELD, VM_OP_SET};
    const uint8_t bad_clear[] = {PUSH(-1), VM_OP_YIELD, VM_OP_CLEAR};
    const uint8_t bad_puts[][14] = {
        {PUSH(-1), PUSH(24), PUSH('A'), PUSH(7), VM_OP_YIELD, VM_OP_PUT},
        {PUSH(40), PUSH(24), PUSH('A'), PUSH(7), VM_OP_YIELD, VM_OP_PUT},
        {PUSH(39), PUSH(25), PUSH('A'), PUSH(7), VM_OP_YIELD, VM_OP_PUT},
        {PUSH(39), PUSH(24), PUSH(127), PUSH(7), VM_OP_YIELD, VM_OP_PUT},
        {PUSH(39), PUSH(24), PUSH('A'), PUSH(128), VM_OP_YIELD, VM_OP_PUT}
    };
    size_t i;
    uint8_t op;

    for (i = 0; i < COUNT(underflow); ++i) {
        expect_fault_after_yield(underflow[i], sizeof underflow[i], VM_ERR_DATA_UNDERFLOW);
    }
    for (op = VM_OP_ADD; op <= VM_OP_GT; ++op) {
        const uint8_t code[] = {PUSH(1), VM_OP_YIELD, op};
        expect_fault_after_yield(code, sizeof code, VM_ERR_DATA_UNDERFLOW);
    }
    for (op = VM_OP_DIV; op <= VM_OP_MOD; ++op) {
        const uint8_t code[] = {PUSH(19), VM_OP_STORE, 0, PUSH(1), PUSH(0), VM_OP_YIELD, op};
        expect_fault_after_yield(code, sizeof code, VM_ERR_DIV_ZERO);
    }
    expect_fault_after_yield(ret_underflow, sizeof ret_underflow, VM_ERR_RETURN_UNDERFLOW);
    expect_fault_after_yield(bad_get, sizeof bad_get, VM_ERR_RAM);
    expect_fault_after_yield(bad_set, sizeof bad_set, VM_ERR_RAM);
    expect_fault_after_yield(bad_clear, sizeof bad_clear, VM_ERR_SCREEN);
    for (i = 0; i < COUNT(bad_puts); ++i) {
        expect_fault_after_yield(bad_puts[i], sizeof bad_puts[i], VM_ERR_SCREEN);
    }
}

static void test_stack_overflow(void)
{
    const uint8_t recurse[] = {VM_OP_CALL, WORD(0), VM_OP_YIELD};
    const uint8_t overflow[][3] = {
        {PUSH(21)}, {VM_OP_DUP}, {VM_OP_LOAD, 0}, {VM_OP_BTN, VM_BUTTON_START}
    };
    Vm vm;
    Vm before;
    size_t i;

    for (i = 0; i < COUNT(overflow); ++i) {
        uint8_t code[VM_DATA_CAPACITY + 6] = {PUSH(42)};

        memset(code + 3, VM_OP_DUP, VM_DATA_CAPACITY - 1);
        code[VM_DATA_CAPACITY + 2] = VM_OP_YIELD;
        memcpy(code + VM_DATA_CAPACITY + 3, overflow[i], sizeof overflow[i]);
        expect_fault_after_yield(code, sizeof code, VM_ERR_DATA_OVERFLOW);
    }

    assert(vm_load(&vm, recurse, sizeof recurse) == VM_READY);
    assert(vm_run_frame(&vm, 0) == VM_ERR_RETURN_OVERFLOW);
    assert(vm.pc == 0 && vm.return_depth == VM_RETURN_CAPACITY);
    for (i = 0; i < VM_RETURN_CAPACITY; ++i) {
        assert(vm.return_stack[i] == 3);
    }
    before = vm;
    assert(vm_run_frame(&vm, 0) == VM_ERR_RETURN_OVERFLOW);
    expect_unchanged(&before, &vm);
}

static void test_budget(void)
{
    /* Счётчик даёт 2047 проходов по четыре команды. */
    const uint8_t at_limit[] = {
        PUSH(2047), PUSH(1), VM_OP_SUB, VM_OP_DUP, VM_OP_JNZ, WORD(3),
        VM_OP_DUP, VM_OP_DROP, VM_OP_YIELD
    };
    const uint8_t too_late[] = {
        PUSH(2047), PUSH(1), VM_OP_SUB, VM_OP_DUP, VM_OP_JNZ, WORD(3),
        VM_OP_DUP, VM_OP_DROP, VM_OP_DUP, VM_OP_YIELD
    };
    const uint8_t forever[] = {VM_OP_JMP, WORD(0)};
    Vm vm;

    assert(VM_FRAME_BUDGET == 8192);
    assert(vm_load(&vm, at_limit, sizeof at_limit) == VM_READY);
    assert(vm_run_frame(&vm, 0) == VM_YIELDED && vm.pc == sizeof at_limit);
    assert(vm.data_depth == 1 && vm.data_stack[0] == 0);
    assert(vm_load(&vm, too_late, sizeof too_late) == VM_READY);
    assert(vm_run_frame(&vm, 0) == VM_ERR_BUDGET && vm.pc == sizeof too_late - 1);
    assert(vm.data_depth == 2 && vm.data_stack[1] == 0);
    assert(vm_load(&vm, forever, sizeof forever) == VM_READY);
    assert(vm_run_frame(&vm, 0) == VM_ERR_BUDGET && vm.pc == 0);
    assert(vm_run_frame(&vm, 0) == VM_ERR_BUDGET);
}

static void tick(Core *core, uint8_t buttons)
{
    assert(core_tick(core, buttons) == CORE_FRAME_READY);
    assert(core->vm.data_depth == 0 && core->vm.return_depth == 0);
}

static void start_game(Core *core)
{
    assert(core_load_game(core) == VM_READY);
    tick(core, CORE_INPUT_START);
    assert(core->vm.ram[STATE] == SERVE);
    tick(core, 0);
    tick(core, CORE_INPUT_START);
    assert(core->vm.ram[STATE] == PLAY);
}

static void place_ball(Core *core, int16_t x, int16_t y, int16_t dx, int16_t dy)
{
    core->vm.ram[BALL_X] = x;
    core->vm.ram[BALL_Y] = y;
    core->vm.ram[DX] = dx;
    core->vm.ram[DY] = dy;
}

static void expect_ball(const Core *core, int16_t x, int16_t y, int16_t dx, int16_t dy)
{
    const int16_t *ram = core->vm.ram;

    assert(ram[BALL_X] == x && ram[BALL_Y] == y && ram[DX] == dx && ram[DY] == dy);
    assert(core_screen(core)->chars[y * VM_SCREEN_WIDTH + x] == 'o');
}

static void test_game_input(void)
{
    Core core;
    const int16_t *ram = core.vm.ram;
    Vm before;
    int i;

    assert(CORE_TICK_MS == 50);
    assert(core_load_game(&core) == VM_READY);
    tick(&core, 0);
    assert(ram[STATE] == TITLE && ram[LIVES] == 3 && ram[SCORE] == 0);
    tick(&core, CORE_INPUT_START);
    assert(ram[STATE] == SERVE);
    for (i = 0; i < 40; ++i) {
        tick(&core, CORE_INPUT_START | CORE_INPUT_LEFT);
    }
    assert(ram[STATE] == SERVE && ram[PADDLE_X] == 1);
    expect_ball(&core, 4, 21, 1, -1);
    for (i = 0; i < 40; ++i) {
        tick(&core, CORE_INPUT_RIGHT);
    }
    assert(ram[PADDLE_X] == 32);
    tick(&core, CORE_INPUT_LEFT | CORE_INPUT_RIGHT);
    assert(ram[PADDLE_X] == 32);
    expect_ball(&core, 35, 21, 1, -1);
    before = core.vm;
    assert(core_tick(&core, CORE_INPUT_EXIT | CORE_INPUT_START) == CORE_EXIT_REQUESTED);
    expect_unchanged(&before, &core.vm);
    tick(&core, CORE_INPUT_START);
    assert(ram[STATE] == PLAY);
}

static void test_collisions_and_score(void)
{
    Core core;
    const int16_t *ram = core.vm.ram;

    start_game(&core);
    place_ball(&core, 38, 12, 1, -1);
    tick(&core, 0);
    expect_ball(&core, 38, 11, -1, -1);
    place_ball(&core, 20, 3, 1, -1);
    tick(&core, 0);
    expect_ball(&core, 21, 3, 1, 1);
    place_ball(&core, 18, 21, 1, 1);
    tick(&core, 0);
    expect_ball(&core, 19, 21, -1, -1);

    place_ball(&core, 5, 9, 1, -1);
    tick(&core, 0);
    expect_ball(&core, 6, 8, 1, -1);
    assert(ram[REMAINING] == BRICK_COUNT && ram[SCORE] == 0);
    place_ball(&core, 4, 9, 1, -1);
    tick(&core, 0);
    expect_ball(&core, 5, 9, 1, 1);
    assert(ram[BOTTOM_LEFT_BRICK] == 0 && ram[REMAINING] == 35 && ram[SCORE] == 10);
    assert(memcmp(core_screen(&core)->chars + 8 * VM_SCREEN_WIDTH + 3, "   ", 3) == 0);

    place_ball(&core, 6, 7, 1, 1);
    tick(&core, 0);
    expect_ball(&core, 6, 8, -1, 1);
    assert(ram[51] == 0 && ram[REMAINING] == 34 && ram[SCORE] == 30);
    assert(memcmp(core_screen(&core)->chars + 20, "030", 3) == 0);
}

static void test_end_of_game(void)
{
    Core core;
    int16_t *ram = core.vm.ram;
    int lives;

    start_game(&core);
    for (lives = 2; lives >= 0; --lives) {
        place_ball(&core, 38, 21, 1, 1);
        tick(&core, 0);
        assert(ram[LIVES] == lives && ram[STATE] == (lives > 0 ? SERVE : LOST));
        expect_ball(&core, 20, 21, 1, -1);
        if (lives > 0) {
            tick(&core, CORE_INPUT_START);
            assert(ram[STATE] == PLAY);
        }
    }
    tick(&core, CORE_INPUT_START);
    assert(ram[STATE] == SERVE && ram[LIVES] == 3 && ram[REMAINING] == BRICK_COUNT);

    tick(&core, 0);
    tick(&core, CORE_INPUT_START);
    assert(ram[STATE] == PLAY);
    memset(ram + BRICK_BASE, 0, BRICK_COUNT * sizeof *ram);
    ram[BOTTOM_LEFT_BRICK] = 1;
    ram[REMAINING] = 1;
    ram[SCORE] = 890;
    place_ball(&core, 4, 9, 1, -1);
    tick(&core, 0);
    assert(ram[STATE] == WON && ram[REMAINING] == 0 && ram[SCORE] == 900);
    assert(ram[BOTTOM_LEFT_BRICK] == 0 && ram[LIVES] == 3);
    assert(memcmp(core_screen(&core)->chars + 20, "900", 3) == 0);
    tick(&core, CORE_INPUT_START);
    assert(ram[STATE] == SERVE && ram[SCORE] == 0 && ram[REMAINING] == BRICK_COUNT);
    assert(ram[BOTTOM_LEFT_BRICK] == 1);
}

int main(void)
{
    test_validation();
    test_data_opcodes();
    test_arithmetic_opcodes();
    test_control_and_buttons();
    test_screen_opcodes();
    test_runtime_faults();
    test_stack_overflow();
    test_budget();
    test_game_input();
    test_collisions_and_score();
    test_end_of_game();
    puts("Все модульные и интеграционные тесты прошли.");
    return 0;
}
