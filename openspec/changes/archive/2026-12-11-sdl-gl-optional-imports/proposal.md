# Proposal

## Why

The SDL OpenGL loader treats ten desktop OpenGL 4.2 and 4.3 entry points as mandatory during `GL.init()`, which causes initialization to fail on strict OpenGL 3.3 Core desktop contexts. Callers also need runtime reporting of indirect-draw availability, framebuffer completeness checks via `GL.checkFramebufferStatus`, and Haxe access to `GL.deleteProgram`.

## What Changes

- Load the ten desktop OpenGL 4.2/4.3 functions (`glMemoryBarrier`, `glBindImageTexture`, `glTexStorage2D`, `glTexStorage3D`, `glDispatchCompute`, `glGetProgramResourceIndex`, `glShaderStorageBlockBinding`, `glMultiDrawElementsIndirect`, `glDebugMessageCallback`, `glDebugMessageControl`) as optional file-scope function pointers so `GL.init()` succeeds on OpenGL 3.3 Core desktop contexts without crashing.
- Guard each optional wrapper against unresolved pointers: direct GL 4.2/4.3 wrappers raise `hl_error("function not resolved")`, and `GL.setDebug` returns `false` when debug callbacks are unavailable.
- Make `GL.getConfigParameter(0)` check at runtime whether `glMultiDrawElementsIndirect` resolved instead of relying only on compile-time `GL_VERSION_4_3`.
- Add `glCheckFramebufferStatus` (`gl_check_framebuffer_status` and `sdl.GL.checkFramebufferStatus`) and expose `sdl.GL.deleteProgram` (backed by the existing `gl_delete_program`, handling `null` safely).

## Capabilities

### New Capabilities

- `sdl-gl`: OpenGL API loading, optional OpenGL 4.2/4.3 entry-point handling, runtime indirect-draw capability reporting, framebuffer completeness checks, and program deletion in `sdl.GL`.

### Modified Capabilities

## Impact

Affects `libs/sdl/GLImports.h`, `libs/sdl/gl.c`, `libs/sdl/sdl/GL.hx`, and adds a native test under `other/tests/`. Existing callers on OpenGL 4.3+ contexts retain full backward compatibility.
