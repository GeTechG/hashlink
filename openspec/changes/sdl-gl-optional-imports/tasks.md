# Tasks

## 1. Optional GL 4.2/4.3 desktop imports and runtime indirect-draw check

- [ ] 1.1 Update `libs/sdl/GLImports.h` and `libs/sdl/gl.c` to declare the ten desktop GL 4.2/4.3 symbols as optional file-scope static function pointers (`GL_IMPORT_OPTIONAL`), load them non-fatally in `GLLoadAPI()`, guard direct wrappers with lazy resolution and `hl_error("function not resolved")`, make `gl_set_debug` return `false` when debug callbacks are unresolved, and update `gl_get_config_parameter(0)` to check `glMultiDrawElementsIndirect != NULL` at runtime. Verify `sdl.hdll` builds cleanly with `env=$(bash .github/scripts/setup-sdl3.sh) && eval "$env" && make`.
- [ ] 1.2 Add `other/tests/SdlGlOptionalImports.hx` and `other/tests/sdl-gl-optional-imports.sh` to verify strict OpenGL 3.3 Core initialization (`MESA_GL_VERSION_OVERRIDE=3.3FC`), runtime `getConfigParameter(0)` reporting, `setDebug` fallback, and `"function not resolved"` errors across all eight direct optional wrappers when `SDL_GL_GetProcAddress` returns `NULL` for the ten optional symbols. Verify `bash other/tests/sdl-gl-optional-imports.sh` passes.

## 2. Framebuffer completeness and program deletion APIs

- [ ] 2.1 Add `glCheckFramebufferStatus` to `libs/sdl/GLImports.h`, implement `gl_check_framebuffer_status` and null-safe `gl_delete_program` (`ZIDX(s)`) in `libs/sdl/gl.c`, and expose `GL.checkFramebufferStatus` and `GL.deleteProgram` in `libs/sdl/sdl/GL.hx`. Verify both bytecode (`bash other/tests/sdl-gl-optional-imports.sh`, `HelloWorld`) and HL/C (`make hlc && ./hlc`) builds and tests pass, confirming complete/incomplete framebuffer status values and valid/null program deletion without GL errors.

## Workflow follow-up

- Run adversarial cross-review (`/ai-brainstorm:ai-review`) on the full branch diff and resolve findings until clean.
- Verify implementation against the change, sync specs, and archive the change as the last commit on the branch.
- Rebase onto `master`, run all repository checks (`check-commit-kinds-test.sh`, `check-commit-kinds.sh`, `openspec/check-test.sh`, `openspec/check.sh`, build, bytecode/HL/C smoke tests, and `other/tests/sdl-gl-optional-imports.sh`), merge into `master`, push, and clean up the branch.
