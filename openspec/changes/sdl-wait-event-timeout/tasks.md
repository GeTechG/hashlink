# Tasks

## 1. Timed SDL3 event waiting

- [ ] 1.1 Implement `sdl_wait_event_timeout` (`DEFINE_PRIM(_BOOL, wait_event_timeout, _I32)`) in `libs/sdl/sdl.c` with negative-timeout clamping to `0`, `hl_blocking(true/false)`, `SDL_EVENT_POLL_SENTINEL` flushing around `SDL_WaitEventTimeout(NULL, timeout_ms)`, and `gc_blocking` balancing in `FileDialogCallback`. Verify by building `hl` and `sdl.hdll` with `env=$(bash .github/scripts/setup-sdl3.sh) && eval "$env" && make`.
- [ ] 1.2 Expose and document `sdl.Sdl.waitEventTimeout(timeoutMs:Int):Bool` (`@:dce @:hlNative("?sdl", "wait_event_timeout")`) in `libs/sdl/sdl/Sdl.hx` and document main-thread restrictions, timeout handling (including Android `SDL_ANDROID_BLOCK_ON_PAUSE`), queue preservation vs `processEvents` dispatch rules, and caller-owned frame pacing in `libs/sdl/README.md`. Verify by reading both files and compiling against `libs/sdl`.
- [ ] 1.3 Add `other/tests/SdlWaitEventTimeout.hx` and `other/tests/sdl-wait-event-timeout.sh` with a hidden event-isolated window, backend-wait-synchronized early wakeup, `FileDialogCallback` blocking-depth verification inside the wait, bounded FIFO worker cancellation with `-k` watchdogs, empty/zero/negative/finite/already-queued/post-timeout/unhandled checks, FIFO window/input/quit delivery and accepted-`Quit` skipping with `Sdl.processEvents`, concurrent HashLink thread GC progress, and both HL bytecode and HL/C builds. Verify with `bash other/tests/sdl-wait-event-timeout.sh` (offscreen and X11/Xvfb) plus `HelloWorld` HL/HL-C smoke tests and existing SDL probes (`sdl-mouse-wheel.sh`, `sdl-window-pixel-size.sh`).

## Workflow follow-up

- Run `/ai-brainstorm:ai-review` across the branch diff with a judge from another model family and resolve findings until clean.
- Archive `sdl-wait-event-timeout` and sync `openspec/specs/sdl-events/spec.md` as the last commit on the branch.
- Rebase onto `origin/master`, run commit-kind, OpenSpec, and build checks, merge to `master`, clean up the branch, and close the tracker issue.
