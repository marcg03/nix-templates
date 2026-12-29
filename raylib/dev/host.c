// `make dev`: runs the game's own main() from a shared library. After a save, main() is told to
// leave its loop, and the main() of the new library runs in the same window. The window and the
// OpenGL context live in libraylib.so, which this program and every version of the game share,
// so they stay alive across runs. Linux only.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <spawn.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include "raylib.h"

#define LIB "build/dev/game.so"
#define POLL_SECONDS 0.1

extern char **environ;

typedef struct {
    int (*main)(int argc, char **argv);
    bool (**shouldReload)(void);
    void *(*keepStart)(void);
    size_t (*keepSize)(void);
} Game;

static bool Symbol(void *lib, const char *name, void *out) {
    void *address = dlsym(lib, name);
    if (!address) TraceLog(LOG_ERROR, "DEV: no %s in the game", name);
    memcpy(out, &address, sizeof address);
    return address != NULL;
}

// dlopen returns the library it already has when the path is the same, so each version gets its
// own file. Old versions are never closed: KEEP variables may still point to their strings.
static bool LoadGame(Game *game) {
    static int version = 0;
    char path[64];
    snprintf(path, sizeof path, "build/dev/game.%d.so", ++version);

    int size = 0;
    unsigned char *bytes = LoadFileData(LIB, &size);
    bool copied = bytes && SaveFileData(path, bytes, size);
    UnloadFileData(bytes);
    if (!copied) return false;

    void *lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!lib) {
        TraceLog(LOG_ERROR, "DEV: %s", dlerror());
        return false;
    }
    Game g;
    if (!Symbol(lib, "main", &g.main) || !Symbol(lib, "DevShouldReload", &g.shouldReload) ||
        !Symbol(lib, "KeepStart", &g.keepStart) || !Symbol(lib, "KeepSize", &g.keepSize))
        return false;
    *game = g;
    return true;
}

static uint64_t Hash(uint64_t h, const void *data, size_t size) { // FNV-1a
    for (const unsigned char *p = data; size--; p++) h = (h ^ *p) * 1099511628211u;
    return h;
}

// Changes whenever a file in dir is saved, added, removed or renamed.
static uint64_t Fingerprint(const char *dir) {
    uint64_t sum = 0; // a sum, so the order of the listing doesn't matter
    FilePathList files = LoadDirectoryFilesEx(dir, NULL, true);
    for (unsigned i = 0; i < files.count; i++) {
        struct stat st;
        if (stat(files.paths[i], &st) != 0) continue;
        uint64_t h = Hash(14695981039346656037u, files.paths[i], strlen(files.paths[i]));
        h = Hash(h, &st.st_mtim.tv_sec, sizeof st.st_mtim.tv_sec);
        h = Hash(h, &st.st_mtim.tv_nsec, sizeof st.st_mtim.tv_nsec);
        sum += Hash(h, &st.st_size, sizeof st.st_size);
    }
    UnloadDirectoryFiles(files);
    return sum;
}

typedef struct {
    const char *dir;
    uint64_t handled, last;
} Watch;

static Watch WatchDir(const char *dir) {
    uint64_t now = Fingerprint(dir);
    return (Watch){ dir, now, now };
}

// True once per change, and only when two polls in a row agree: an editor may still be writing.
static bool Changed(Watch *w) {
    uint64_t now = Fingerprint(w->dir);
    bool settled = now == w->last;
    w->last = now;
    if (!settled || now == w->handled) return false;
    w->handled = now;
    return true;
}

static int64_t ModTime(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 ? (int64_t)st.st_mtim.tv_sec * 1000000000 + st.st_mtim.tv_nsec : 0;
}

static Watch src, assets;
static int64_t loaded; // ModTime of the library that was loaded last
static Game next;
static bool reload; // next is ready

// The game calls this once per frame, through WindowShouldClose.
static bool ShouldReload(void) {
    static pid_t build = 0; // the running `make`, 0 when there is none
    static double nextPoll = 0;
    if (reload) return true;
    if (GetTime() < nextPoll) return false;
    nextPoll = GetTime() + POLL_SECONDS;

    bool changed = Changed(&assets);

    // The build runs in the background, so the game keeps moving while it compiles.
    int status;
    if (build && waitpid(build, &status, WNOHANG) == build) {
        build = 0;
        if (status != 0)
            TraceLog(LOG_WARNING, "DEV: build failed, still running the previous code");
        else if (ModTime(LIB) != loaded)
            changed = true;
    }
    if (!build && Changed(&src)) {
        char *args[] = { "make", "-s", LIB, NULL };
        if (posix_spawnp(&build, "make", NULL, NULL, args, environ) != 0) {
            build = 0;
            TraceLog(LOG_ERROR, "DEV: could not run make");
        }
    }
    // While a build runs, its library may be half written: the reload after it covers assets too.
    static bool pending = false;
    pending = pending || changed;
    if (!pending || build) return false;
    pending = false;

    // Also for a change in assets/ only: a new copy of the library has fresh globals and statics.
    loaded = ModTime(LIB);
    reload = LoadGame(&next);
    if (!reload) TraceLog(LOG_WARNING, "DEV: still running the previous code");
    return reload;
}

int main(int argc, char **argv) {
    src = WatchDir("src");
    assets = WatchDir("assets");
    loaded = ModTime(LIB);
    Game game;
    if (!LoadGame(&game)) return 1;

    int result;
    for (;;) {
        *game.shouldReload = ShouldReload;
        result = game.main(argc, argv);
        if (!reload) break; // the game ended by itself, or the window was closed

        if (next.keepSize() == game.keepSize())
            memcpy(next.keepStart(), game.keepStart(), next.keepSize());
        else
            TraceLog(LOG_WARNING, "DEV: KEEP variables changed size, starting them over");
        game = next;
        reload = false;
        TraceLog(LOG_INFO, "DEV: reloaded");
    }
    if (IsWindowReady()) CloseWindow();
    return result;
}
