# Design

## Context

`libs/sdl/gl.c` expands `GLImports.h` twice on desktop non-Apple targets: once at file scope to declare function pointers and once inside `GLLoadAPI()` to load every entry point with `SDL_GL_GetProcAddress`, returning `1` on any `NULL`. `sdl.Window.new()` calls `GL.init()` unconditionally, so any missing GL 4.2/4.3 symbol aborts window creation. See `proposal.md` for motivation.

## Goals / Non-Goals

**Goals:**
- Allow `GLLoadAPI()` to succeed when the ten desktop GL 4.2/4.3 functions are absent, while still keeping GL 3.3 Core symbols (including `glCheckFramebufferStatus`) mandatory.
- Prevent null-pointer dereferences when optional wrappers are called on drivers without those symbols.
- Keep all non-desktop targets (macOS, iOS/tvOS, Android/GLES, Mesa/OSMesa, console) compiling and behaving consistently without unused-symbol warnings or macro collisions.

**Non-Goals:**
- Changing `libs/mesa/` or modifying existing `GL_IMPORT_OPT` callers (`gl_copy_image_sub_data`, `gl_multi_draw_elements_indirect_count`).
- Adding runtime GL version string parsing to suppress pointers returned by GLX trampolines; resolution follows `SDL_GL_GetProcAddress` directly.

## Decisions

- **Separate `GL_IMPORT_OPTIONAL` macro in `GLImports.h`**: Rather than reusing the local-scope `GL_IMPORT_OPT` macro inside `GLLoadAPI()`, define `GL_IMPORT_OPTIONAL(fun, t)` in `GLImports.h` (defaulting to empty when undefined, e.g. on GLES/Apple/console). In `gl.c`, file-scope expansion declares `static PFNGL##t##PROC fun = NULL;` and `GLLoadAPI()` assigns `fun = (PFNGL##t##PROC)SDL_GL_GetProcAddress(#fun);` without returning an error on `NULL`. Re-running `GL.init()` on a different context refreshes all ten pointers cleanly.
- **Guarded lazy resolution helper `GL_REQUIRE_OPT(fun, t)`**: On desktop dynamic-loading builds (`!defined(HL_CONSOLE) && !defined(HL_GLES) && !defined(__APPLE__)`), each of the eight direct optional wrappers checks `if (!fun) { fun = (PFNGL##t##PROC)SDL_GL_GetProcAddress(#fun); if (!fun) hl_error("function not resolved"); }` before invoking `fun`. On other targets `GL_REQUIRE_OPT` expands to nothing so existing `#ifndef __APPLE__` / `ES_NOT_SUPPORTED` / linked-symbol paths remain unchanged.
- **`gl_set_debug` returns `false` when unresolved**: `GL.setDebug` already returns `Bool` to report whether GL debug output is supported (`false` when `GL_VERSION_4_3` is undefined). Checking and lazily resolving `glDebugMessageControl` and `glDebugMessageCallback` and returning `false` if either is `NULL` avoids calling `glEnable`/`glDisable(GL_DEBUG_OUTPUT)` (which produces `GL_INVALID_ENUM` on strict GL 3.3) and matches non-4.3 builds.
- **Runtime `gl_get_config_parameter(0)`**: Under `#ifdef GL_VERSION_4_3` on desktop dynamic-loading builds, check `glMultiDrawElementsIndirect != NULL ? 1 : 0` (also attempting resolution if `glMultiDrawElementsIndirect` is still `NULL` is avoided after `GLLoadAPI()`, or `GLLoadAPI()` already loaded it; checking `glMultiDrawElementsIndirect != NULL` directly reflects what `GLLoadAPI()` resolved without making an extra loader call every query).
- **`glCheckFramebufferStatus` and `gl_delete_program`**: Add `GL_IMPORT(glCheckFramebufferStatus, CHECKFRAMEBUFFERSTATUS)` (GL 3.0 Core, present in `glcorearb.h`, `glext.h`, `OpenGL/gl3.h`, and GLES 3 headers), wrap it in `gl_check_framebuffer_status` / `GL.checkFramebufferStatus`, expose `GL.deleteProgram`, and use `ZIDX(s)` in `gl_delete_program` so `GL.deleteProgram(null)` passes `0` (a GL no-op) instead of dereferencing `NULL`.

## Risks / Trade-offs

- **GLX context-independent trampolines on Linux** → On X11/GLX, `glXGetProcAddress` may return non-NULL dispatch stubs even on a 3.3 Core context. The native test suite tests both real strict GL 3.3 Core (`MESA_GL_VERSION_OVERRIDE=3.3FC`) and simulated `NULL` returns via an `LD_PRELOAD` `SDL_GL_GetProcAddress` interposer so both real driver initialization and `NULL`-pointer handling are verified on Linux.
