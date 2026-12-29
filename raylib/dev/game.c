// Linked into build/dev/game.so only, next to src/*.c.
#include <stddef.h>
#include "raylib.h"
#include "../src/keep.h"

// The game's calls to these four raylib functions land here (-Wl,--wrap in the Makefile), so its
// main() can run again and again in one window. __real_X is raylib's own X.
void __real_SetConfigFlags(unsigned int flags);
void __real_InitWindow(int width, int height, const char *title);
bool __real_WindowShouldClose(void);

bool (*DevShouldReload)(void); // set by dev/host.c

void __wrap_SetConfigFlags(unsigned int flags) {
    if (!IsWindowReady()) __real_SetConfigFlags(flags);
}

void __wrap_InitWindow(int width, int height, const char *title) {
    if (IsWindowReady())
        SetWindowTitle(title);
    else
        __real_InitWindow(width, height, title);
}

// "Yes" also when there is new code: main() leaves its loop, cleans up and returns.
bool __wrap_WindowShouldClose(void) { return DevShouldReload() || __real_WindowShouldClose(); }

void __wrap_CloseWindow(void) {} // dev/host.c closes it at the end

// Where the KEEP variables are. For a section whose name is a valid C identifier, the linker
// defines __start_/__stop_ symbols.
KEEP int keep_not_empty = 1; // the section must exist, or there are no symbols
extern char __start_keep[], __stop_keep[];

void *KeepStart(void) { return __start_keep; }
size_t KeepSize(void) { return (size_t)(__stop_keep - __start_keep); }
