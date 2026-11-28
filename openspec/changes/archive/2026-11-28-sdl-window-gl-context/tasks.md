# Tasks

## 1. Checked OpenGL window binding

- [x] 1.1 Add and document the checked Haxe method and its Boolean native. Verify the SDL build and compile a Haxe caller that uses both the checked method and the legacy method.
- [x] 1.2 Run `bash other/tests/sdl-window-context.sh` with Xvfb and Mesa. It observes distinct output in the two windows, reads back the same GL resource after each switch, and checks restoration, target destruction, and rejected bindings. Pass a directory containing the previous `sdl.hdll` to check the bytecode fallback.

The Windows recovery probe uses the same test class. Compile with `haxe -cp libs/sdl -cp other/tests -main SdlWindowContext -hl sdl-window-context.hl`, then run `hl sdl-window-context.hl --wgl` on Windows. It requires a driver that chooses incompatible pixel formats for one of the target configurations.

## Workflow follow-up

- Verify the native probe against the scenarios, sync the main spec, and archive the change before the landing checks.
