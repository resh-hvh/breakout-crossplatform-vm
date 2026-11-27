#include "vm.h"

#include <string.h>

static const uint8_t instruction_sizes[] = {
    1, 3, 2, 2, 1, 1, 1, 1, /* 00–07 */
    1, 1, 1, 1, 1, 1, 1, 1, /* 08–0F */
    3, 3, 3, 3, 1, 2, 1, 1, /* 10–17 */
    5                       /* 18, заголовок TEXT */
};

static uint16_t read_u16(const uint8_t *bytes)
{
    return (uint16_t)((uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8));
}

static int16_t signed_word(uint16_t bits)
{
    /* Перед приведением к int16_t восстанавливаем значение в его диапазоне. */
    int32_t value = (int32_t)bits;
    if (value > INT16_MAX) {
        value -= INT32_C(65536);
    }
    return (int16_t)value;
}

static void clear_screen(VmScreen *screen, uint8_t attr)
{
    memset(screen->chars, 0x20, sizeof screen->chars);
    memset(screen->attrs, attr, sizeof screen->attrs);
}

static int valid_glyph(int16_t glyph)
{
    return glyph >= 0x20 && glyph <= 0x7E;
}

static int valid_attr(int16_t attr)
{
    return attr >= 0 && attr <= 127;
}

static int instruction_start(const Vm *vm, uint16_t address)
{
    return address < vm->code_size &&
           (vm->boundaries[address / 8u] & (1u << (address % 8u))) != 0;
}

static VmStatus decode(const uint8_t *code, uint16_t remaining, uint8_t *size)
{
    uint8_t opcode = code[0];
    uint8_t length;

    /* Вызывающая сторона гарантирует наличие байта опкода. */
    if (opcode >= sizeof instruction_sizes) {
        return VM_ERR_OPCODE;
    }
    length = instruction_sizes[opcode];
    if (length > remaining) {
        return VM_ERR_TRUNCATED;
    }

    switch (opcode) {
    case VM_OP_LOAD:
    case VM_OP_STORE:
        if (code[1] >= VM_RAM_CELLS) {
            return VM_ERR_RAM;
        }
        break;
    case VM_OP_BTN:
        if (code[1] > VM_BUTTON_EXIT) {
            return VM_ERR_BUTTON;
        }
        break;
    case VM_OP_TEXT: {
        uint8_t count = code[4];
        uint8_t i;

        if (length + count > remaining) {
            return VM_ERR_TRUNCATED;
        }
        if (count == 0 || code[1] + count > VM_SCREEN_WIDTH ||
            code[2] >= VM_SCREEN_HEIGHT || !valid_attr(code[3])) {
            return VM_ERR_SCREEN;
        }
        for (i = 0; i < count; ++i) {
            if (!valid_glyph(code[length + i])) {
                return VM_ERR_SCREEN;
            }
        }
        length = (uint8_t)(length + count);
        break;
    }
    default:
        break;
    }

    *size = length;
    return VM_READY;
}

static VmStatus validate_program(Vm *vm)
{
    uint16_t pc = 0;

    while (pc < vm->code_size) {
        uint8_t size;
        VmStatus status = decode(vm->code + pc, (uint16_t)(vm->code_size - pc), &size);
        if (status != VM_READY) {
            return status;
        }
        vm->boundaries[pc / 8u] |= (uint8_t)(1u << (pc % 8u));
        pc = (uint16_t)(pc + size);
    }

    /* Карта полностью построена, поэтому можно проверить переходы вперёд. */
    for (pc = 0; pc < vm->code_size;) {
        const uint8_t *code = vm->code + pc;
        uint8_t opcode = code[0];
        uint16_t next = (uint16_t)(pc + instruction_sizes[opcode]);

        if (opcode == VM_OP_TEXT) {
            next = (uint16_t)(next + code[4]);
        } else if (opcode >= VM_OP_JMP && opcode <= VM_OP_CALL) {
            if (!instruction_start(vm, read_u16(code + 1)) ||
                (opcode == VM_OP_CALL && !instruction_start(vm, next))) {
                return VM_ERR_ADDRESS;
            }
        }
        pc = next;
    }
    return VM_READY;
}

VmStatus vm_load(Vm *vm, const uint8_t *code, size_t size)
{
    memset(vm, 0, sizeof *vm);
    vm->code = code;
    clear_screen(&vm->screen, 7);

    if (code == NULL || size == 0 || size > VM_CODE_MAX) {
        vm->fault = VM_ERR_PROGRAM;
    } else {
        vm->code_size = (uint16_t)size;
        vm->fault = validate_program(vm);
    }
    return vm->fault;
}

static int32_t binary_result(uint8_t opcode, int32_t a, int32_t b)
{
    switch (opcode) {
    case VM_OP_ADD: return a + b;
    case VM_OP_SUB: return a - b;
    case VM_OP_MUL: return a * b;
    case VM_OP_DIV: return a / b;
    case VM_OP_MOD: return a % b;
    case VM_OP_EQ:  return a == b;
    case VM_OP_LT:  return a < b;
    case VM_OP_GT:  return a > b;
    default:        return 0;
    }
}

static VmStatus execute(Vm *vm, const uint8_t *code, uint16_t next, uint8_t buttons)
{
    uint8_t opcode = code[0];
    uint8_t depth = vm->data_depth;
    int16_t *stack = vm->data_stack;

    switch (opcode) {
    case VM_OP_YIELD:
        vm->pc = next;
        return VM_YIELDED;

    case VM_OP_DUP:
    case VM_OP_PUSH:
    case VM_OP_LOAD:
    case VM_OP_BTN:
        if (depth == VM_DATA_CAPACITY) {
            return VM_ERR_DATA_OVERFLOW;
        }
        if (opcode == VM_OP_DUP) {
            if (depth == 0) {
                return VM_ERR_DATA_UNDERFLOW;
            }
            stack[depth] = stack[depth - 1];
        } else if (opcode == VM_OP_PUSH) {
            stack[depth] = signed_word(read_u16(code + 1));
        } else if (opcode == VM_OP_LOAD) {
            stack[depth] = vm->ram[code[1]];
        } else {
            stack[depth] = (int16_t)((buttons >> code[1]) & 1u);
        }
        ++vm->data_depth;
        break;

    case VM_OP_STORE:
    case VM_OP_DROP:
        if (depth == 0) {
            return VM_ERR_DATA_UNDERFLOW;
        }
        if (opcode == VM_OP_STORE) {
            vm->ram[code[1]] = stack[depth - 1];
        }
        --vm->data_depth;
        break;

    case VM_OP_GET:
    case VM_OP_SET: {
        uint8_t needed = (uint8_t)(opcode == VM_OP_GET ? 1 : 2);
        int16_t address;

        if (depth < needed) {
            return VM_ERR_DATA_UNDERFLOW;
        }
        address = stack[depth - needed];
        if (address < 0 || address >= VM_RAM_CELLS) {
            return VM_ERR_RAM;
        }
        if (opcode == VM_OP_GET) {
            stack[depth - 1] = vm->ram[(uint16_t)address];
        } else {
            vm->ram[(uint16_t)address] = stack[depth - 1];
            vm->data_depth -= 2;
        }
        break;
    }

    case VM_OP_ADD:
    case VM_OP_SUB:
    case VM_OP_MUL:
    case VM_OP_DIV:
    case VM_OP_MOD:
    case VM_OP_EQ:
    case VM_OP_LT:
    case VM_OP_GT: {
        int32_t b;
        int32_t result;

        if (depth < 2) {
            return VM_ERR_DATA_UNDERFLOW;
        }
        b = stack[depth - 1];
        if (b == 0 && (opcode == VM_OP_DIV || opcode == VM_OP_MOD)) {
            return VM_ERR_DIV_ZERO;
        }
        result = binary_result(opcode, stack[depth - 2], b);
        stack[depth - 2] = signed_word((uint16_t)result);
        --vm->data_depth;
        break;
    }

    case VM_OP_JMP:
    case VM_OP_JZ:
    case VM_OP_JNZ:
    case VM_OP_CALL: {
        uint16_t target = read_u16(code + 1);

        if (!instruction_start(vm, target)) {
            return VM_ERR_ADDRESS;
        }
        if (opcode == VM_OP_CALL) {
            if (!instruction_start(vm, next)) {
                return VM_ERR_ADDRESS;
            }
            if (vm->return_depth == VM_RETURN_CAPACITY) {
                return VM_ERR_RETURN_OVERFLOW;
            }
            vm->return_stack[vm->return_depth++] = next;
        } else if (opcode != VM_OP_JMP) {
            int nonzero;

            if (depth == 0) {
                return VM_ERR_DATA_UNDERFLOW;
            }
            nonzero = stack[depth - 1] != 0;
            --vm->data_depth;
            if (nonzero != (opcode == VM_OP_JNZ)) {
                break;
            }
        }
        next = target;
        break;
    }

    case VM_OP_RET:
        if (vm->return_depth == 0) {
            return VM_ERR_RETURN_UNDERFLOW;
        }
        next = vm->return_stack[vm->return_depth - 1];
        if (!instruction_start(vm, next)) {
            return VM_ERR_ADDRESS;
        }
        --vm->return_depth;
        break;

    case VM_OP_CLEAR:
        if (depth == 0) {
            return VM_ERR_DATA_UNDERFLOW;
        }
        if (!valid_attr(stack[depth - 1])) {
            return VM_ERR_SCREEN;
        }
        clear_screen(&vm->screen, (uint8_t)stack[depth - 1]);
        --vm->data_depth;
        break;

    case VM_OP_PUT: {
        int16_t x, y, glyph, attr;
        uint16_t index;

        if (depth < 4) {
            return VM_ERR_DATA_UNDERFLOW;
        }
        x = stack[depth - 4];
        y = stack[depth - 3];
        glyph = stack[depth - 2];
        attr = stack[depth - 1];
        if (x < 0 || x >= VM_SCREEN_WIDTH || y < 0 || y >= VM_SCREEN_HEIGHT ||
            !valid_glyph(glyph) || !valid_attr(attr)) {
            return VM_ERR_SCREEN;
        }
        index = (uint16_t)((uint16_t)y * VM_SCREEN_WIDTH + (uint16_t)x);
        vm->screen.chars[index] = (uint8_t)glyph;
        vm->screen.attrs[index] = (uint8_t)attr;
        vm->data_depth -= 4;
        break;
    }

    case VM_OP_TEXT: {
        /* Декодер уже проверил всю строку и границы до первой записи. */
        uint16_t index = (uint16_t)(code[2] * VM_SCREEN_WIDTH + code[1]);
        memcpy(vm->screen.chars + index, code + 5, code[4]);
        memset(vm->screen.attrs + index, code[3], code[4]);
        break;
    }

    default:
        return VM_ERR_OPCODE;
    }

    vm->pc = next;
    return VM_READY;
}

VmStatus vm_run_frame(Vm *vm, uint8_t buttons)
{
    uint16_t executed;

    if (vm->fault != VM_READY) {
        return vm->fault;
    }

    for (executed = 0; executed < VM_FRAME_BUDGET; ++executed) {
        uint16_t pc = vm->pc;
        const uint8_t *code;
        uint8_t size;
        VmStatus status;

        if (!instruction_start(vm, pc)) {
            vm->fault = VM_ERR_ADDRESS;
            return vm->fault;
        }
        code = vm->code + pc;
        status = decode(code, (uint16_t)(vm->code_size - pc), &size);
        if (status == VM_READY) {
            status = execute(vm, code, (uint16_t)(pc + size), buttons);
        }
        if (status == VM_YIELDED) {
            return status;
        }
        if (status != VM_READY) {
            vm->fault = status;
            return status;
        }
    }

    vm->fault = VM_ERR_BUDGET;
    return vm->fault;
}
