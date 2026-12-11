#!/usr/bin/env bash
set -euo pipefail

# Run after building HashLink and its SDL library.
# Verifies strict OpenGL 3.3 Core initialization, missing optional GL 4.2/4.3
# symbol handling via an LD_PRELOAD SDL_GL_GetProcAddress interposer, full GL 4.3+
# compatibility, checkFramebufferStatus, and deleteProgram.
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT

export LD_LIBRARY_PATH="$root${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export SDL_VIDEO_DRIVER=x11 LIBGL_ALWAYS_SOFTWARE=1
export __GLX_VENDOR_LIBRARY_NAME=${__GLX_VENDOR_LIBRARY_NAME:-mesa}
if [[ -z ${__EGL_VENDOR_LIBRARY_FILENAMES:-} && -r /usr/share/glvnd/egl_vendor.d/50_mesa.json ]]; then
    export __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json
fi

timeout 30 haxe -cp "$root/libs/sdl" -cp "$root/other/tests" -main SdlGlOptionalImports -hl "$scratch/test.hl"

# 1. Strict OpenGL 3.3 Core context under Mesa llvmpipe
(
    cd "$root"
    MESA_GL_VERSION_OVERRIDE=3.3FC MESA_GLSL_VERSION_OVERRIDE=330 \
        timeout 30 xvfb-run -a "$root/hl" "$scratch/test.hl" --strict-33
)

# 2. Strict OpenGL 3.3 Core with SDL_GL_GetProcAddress returning NULL for all 10 optional GL 4.2/4.3 symbols
cat > "$scratch/null_optional_gl.c" <<'EOF'
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>

typedef void (*fn_ptr)(void);
typedef fn_ptr (*get_proc_fn)(const char *);
typedef void *(*get_ctx_fn)(void);

static const char *const OPTIONAL_PROCS[] = {
    "glMemoryBarrier",
    "glBindImageTexture",
    "glTexStorage2D",
    "glTexStorage3D",
    "glDispatchCompute",
    "glGetProgramResourceIndex",
    "glShaderStorageBlockBinding",
    "glMultiDrawElementsIndirect",
    "glDebugMessageCallback",
    "glDebugMessageControl",
    NULL
};

static int is_optional_proc(const char *proc) {
    if (!proc) return 0;
    for (int i = 0; OPTIONAL_PROCS[i] != NULL; i++) {
        if (strcmp(proc, OPTIONAL_PROCS[i]) == 0)
            return 1;
    }
    return 0;
}

static void *resolve_sdl_sym(const char *name) {
    void *sym = dlsym(RTLD_NEXT, name);
    if (!sym) {
        void *sdl = dlopen("libSDL3.so.0", RTLD_LAZY | RTLD_NOLOAD);
        if (!sdl) sdl = dlopen("libSDL3.so", RTLD_LAZY | RTLD_NOLOAD);
        if (sdl) sym = dlsym(sdl, name);
    }
    return sym;
}

fn_ptr SDL_GL_GetProcAddress(const char *proc) {
    static get_proc_fn real_get_proc = NULL;
    static get_ctx_fn real_get_ctx = NULL;
    static void *capable_ctx = NULL;
    if (!real_get_proc)
        real_get_proc = (get_proc_fn)resolve_sdl_sym("SDL_GL_GetProcAddress");
    if (!real_get_ctx)
        real_get_ctx = (get_ctx_fn)resolve_sdl_sym("SDL_GL_GetCurrentContext");

    if (is_optional_proc(proc)) {
        const char *mode = getenv("HL_TEST_OPT_MODE");
        if (mode && strcmp(mode, "first-ctx-only") == 0 && real_get_ctx) {
            void *ctx = real_get_ctx();
            if (ctx && !capable_ctx)
                capable_ctx = ctx;
            if (!ctx || ctx != capable_ctx)
                return NULL;
        } else {
            return NULL;
        }
    }
    return real_get_proc ? real_get_proc(proc) : NULL;
}
EOF

cc -shared -fPIC -O2 -o "$scratch/libnull_optional_gl.so" "$scratch/null_optional_gl.c" -ldl

(
    cd "$root"
    LD_PRELOAD="$scratch/libnull_optional_gl.so" \
        MESA_GL_VERSION_OVERRIDE=3.3FC MESA_GLSL_VERSION_OVERRIDE=330 \
        timeout 30 xvfb-run -a "$root/hl" "$scratch/test.hl" --missing-optional
)

# 3. Switching between two live contexts with different optional symbol availability
(
    cd "$root"
    LD_PRELOAD="$scratch/libnull_optional_gl.so" \
        HL_TEST_OPT_MODE=first-ctx-only \
        timeout 30 xvfb-run -a "$root/hl" "$scratch/test.hl" --context-switch
)

# 4. OpenGL 4.3+ context where optional symbols resolve
(
    cd "$root"
    timeout 30 xvfb-run -a "$root/hl" "$scratch/test.hl" --full-gl
)
