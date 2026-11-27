#include "core.h"
#include "../vm/bytecode.h"

VmStatus core_load_game(Core *core)
{
    core->start_held = 0;
    return vm_load(&core->vm, breakout_bytecode, BREAKOUT_BYTECODE_SIZE);
}

CoreStatus core_tick(Core *core, uint8_t held_buttons)
{
    uint8_t start;
    uint8_t buttons;

    if ((held_buttons & CORE_INPUT_EXIT) != 0) {
        return CORE_EXIT_REQUESTED;
    }

    start = (uint8_t)(held_buttons & CORE_INPUT_START);
    buttons = (uint8_t)(held_buttons & (CORE_INPUT_LEFT | CORE_INPUT_RIGHT));
    if (start != 0 && core->start_held == 0) {
        buttons = (uint8_t)(buttons | CORE_INPUT_START);
    }
    core->start_held = start;

    if (vm_run_frame(&core->vm, buttons) != VM_YIELDED) {
        return CORE_VM_ERROR;
    }
    return CORE_FRAME_READY;
}

const VmScreen *core_screen(const Core *core)
{
    return &core->vm.screen;
}
