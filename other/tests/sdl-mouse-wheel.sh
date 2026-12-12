#!/usr/bin/env bash
set -euo pipefail

# Linux probe. Build hl and sdl.hdll from this checkout and make SDL3 available to pkg-config.
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
cd "$root"

export LD_LIBRARY_PATH="$root${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export SDL_VIDEO_DRIVER=offscreen LIBGL_ALWAYS_SOFTWARE=1

cat > "$scratch/mouse_wheel.c" <<'EOF'
#include <SDL3/SDL.h>
#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>

static void push_wheel(SDL_Window *window, float x, float y, float mouse_x, float mouse_y, SDL_MouseWheelDirection direction) {
    SDL_Event event = {0};
    event.type = SDL_EVENT_MOUSE_WHEEL;
    event.wheel.windowID = SDL_GetWindowID(window);
    event.wheel.x = x;
    event.wheel.y = y;
    event.wheel.mouse_x = mouse_x;
    event.wheel.mouse_y = mouse_y;
    event.wheel.direction = direction;
    if (!SDL_PushEvent(&event)) abort();
}

bool SDL_SetWindowTitle(SDL_Window *window, const char *title) {
    bool (*set_title)(SDL_Window *, const char *) = dlsym(RTLD_NEXT, "SDL_SetWindowTitle");
    if (!set_title) abort();
    if (!set_title(window, title)) return false;
    if (strcmp(title, "SDL wheel probe first") == 0) {
        push_wheel(window, 0.25f, -0.75f, 17.5f, 23.25f, SDL_MOUSEWHEEL_NORMAL);
        push_wheel(window, 0.25f, -0.75f, 17.5f, 23.25f, SDL_MOUSEWHEEL_FLIPPED);
    }
    if (strcmp(title, "SDL wheel probe second") == 0) {
        push_wheel(window, 0.0f, -0.5f, 31.75f, 43.5f, SDL_MOUSEWHEEL_NORMAL);
        push_wheel(window, 0.25f, 0.0f, 37.5f, 47.75f, SDL_MOUSEWHEEL_NORMAL);
    }
    return true;
}
EOF

read -r -a sdl_flags <<< "$(timeout 15 pkg-config --cflags --libs sdl3)"
timeout 30 cc -shared -fPIC -Wall -Wextra -o "$scratch/mouse_wheel.so" \
    "$scratch/mouse_wheel.c" -ldl "${sdl_flags[@]}"
timeout 30 haxe -cp libs/sdl -cp other/tests -main SdlMouseWheel -hl "$scratch/test.hl"
timeout 20 env LD_PRELOAD="$scratch/mouse_wheel.so" ./hl "$scratch/test.hl"
