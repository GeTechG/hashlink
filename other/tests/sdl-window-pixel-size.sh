#!/usr/bin/env bash
set -euo pipefail

# Linux probe. Run after building hl and sdl.hdll, with SDL3 available to pkg-config.
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
cd "$root"

export LD_LIBRARY_PATH="$root${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export SDL_VIDEO_DRIVER=offscreen LIBGL_ALWAYS_SOFTWARE=1

timeout 30 haxe -cp libs/sdl -cp other/tests -main SdlWindowPixelSize -hl "$scratch/test.hl"
timeout 20 ./hl "$scratch/test.hl"

cat > "$scratch/window_metrics.c" <<'EOF'
#include <SDL3/SDL.h>
#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>

bool SDL_GetWindowSizeInPixels(SDL_Window *window, int *width, int *height) {
    if (!window) return false;
    if (width) *width = 177;
    if (height) *height = 131;
    return true;
}

bool SDL_SetWindowTitle(SDL_Window *window, const char *title) {
    bool (*set_title)(SDL_Window *, const char *) = dlsym(RTLD_NEXT, "SDL_SetWindowTitle");
    if (!set_title) abort();
    if (!set_title(window, title)) return false;
    if (strcmp(title, "SDL display scale probe") == 0) {
        SDL_Event event = {0};
        event.type = SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED;
        event.window.windowID = SDL_GetWindowID(window);
        if (!SDL_PushEvent(&event)) abort();
    }
    return true;
}
EOF

read -r -a sdl_flags <<< "$(timeout 15 pkg-config --cflags --libs sdl3)"
timeout 30 cc -shared -fPIC -Wall -Wextra -o "$scratch/window_metrics.so" \
    "$scratch/window_metrics.c" -ldl "${sdl_flags[@]}"
timeout 20 env LD_PRELOAD="$scratch/window_metrics.so" ./hl "$scratch/test.hl" --interposed
