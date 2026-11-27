#include "../../src/core/core.h"

#include <emscripten/emscripten.h>

static Core core;
static double next_tick_ms;

EM_JS(int, web_read_buttons, (void), {
    return globalThis["breakoutWeb"]["readButtons"]();
});

EM_JS(void, web_draw_screen, (const uint8_t *chars, const uint8_t *attrs,
                             int width, int height), {
    const size = width * height;
    globalThis["breakoutWeb"]["draw"](
        HEAPU8.subarray(chars, chars + size), HEAPU8.subarray(attrs, attrs + size),
        width, height);
});

EM_JS(void, web_stop, (int fault), {
    globalThis["breakoutWeb"]["stop"](fault);
});

static void frame(void)
{
    double now = emscripten_get_now();
    CoreStatus result;
    const VmScreen *screen;

    if (now < next_tick_ms) {
        return;
    }
    /* После паузы вкладки запускаем один тик и продолжаем отсчёт от него. */
    if (now - next_tick_ms >= CORE_TICK_MS) {
        next_tick_ms = now;
    }
    next_tick_ms += CORE_TICK_MS;

    result = core_tick(&core, (uint8_t)web_read_buttons());
    if (result != CORE_FRAME_READY) {
        emscripten_cancel_main_loop();
        web_stop(result == CORE_VM_ERROR ? (int)core.vm.fault : 0);
        return;
    }

    screen = core_screen(&core);
    web_draw_screen(screen->chars, screen->attrs, VM_SCREEN_WIDTH, VM_SCREEN_HEIGHT);
}

int main(void)
{
    if (core_load_game(&core) != VM_READY) {
        web_stop((int)core.vm.fault);
        return 1;
    }

    next_tick_ms = emscripten_get_now();
    emscripten_set_main_loop(frame, 0, 1);
    return 0;
}
