# Design

## Context

See `proposal.md` for motivation. Currently `libs/sdl/sdl.c` drains events non-blockingly via `SDL_PollEvent` inside `event_loop`, and `libs/sdl/sdl/Sdl.hx` exposes `processEvents` and `delay`. SDL3 provides `SDL_WaitEventTimeout(SDL_Event *event, Sint32 timeoutMS)` (available since SDL 3.2.0) and uses internal `SDL_EVENT_POLL_SENTINEL` markers to delimit poll batches.

## Goals / Non-Goals

**Goals:**
- Expose a main-thread bounded event wait (`sdl.Sdl.waitEventTimeout(timeoutMs:Int):Bool`) in milliseconds that pairs cleanly with `sdl.Sdl.processEvents`.
- Guarantee zero dropped, duplicated, or reordered events across waiting and polling.
- Keep other HashLink runtime threads and stop-the-world garbage collection unblocked while waiting.
- Support both HL bytecode (`sdl.hdll`) and HL/C builds cleanly.

**Non-Goals:**
- Implementing frame-pacing or render-skip policies (these stay with the calling application).
- Supporting indefinite blocking via negative timeouts.
- Changing `sdl.Event` field layout or existing `sdl.Sdl.processEvents` semantics.

## Decisions

- **Wait without popping (`SDL_WaitEventTimeout(NULL, timeout_ms)`) instead of popping and stashing an `SDL_Event`**:
  Passing `NULL` waits until an event is available while leaving the waking event and any subsequent events untouched in SDL's queue. `Sdl.processEvents` (and raw `event_poll`) then read the unmodified FIFO queue, delivering every event once in order with zero hidden native stash state across `Sdl.quit()` / re-init. It also avoids an SDL3 temporary-memory hazard: popping an event moves pointer payloads (`text.text`, `edit.text`, `drop.data`) into TLS temporary memory freed by the next `SDL_PumpEvents()`, whereas leaving the event queued preserves its memory until `event_loop` copies it into HashLink bytes.
- **Flush `SDL_EVENT_POLL_SENTINEL` before and after `SDL_WaitEventTimeout`**:
  In SDL3, `SDL_WaitEventTimeout` pumps events with a poll sentinel and ignores sentinels during positive-timeout waits. A sentinel left ahead of newly posted events causes the immediately following `SDL_PollEvent` (inside `Sdl.processEvents`) or a zero-timeout wait to consume only the sentinel and return `false`, delaying event delivery by an extra cycle. Calling `SDL_FlushEvent(SDL_EVENT_POLL_SENTINEL)` before and after `SDL_WaitEventTimeout` removes stale sentinels and decrements SDL's pending-sentinel counter via `SDL_CutEvent`, without touching any real events.
- **Clamp negative `timeoutMs` values to `0`**:
  SDL3 treats negative `timeoutMS` as an infinite wait, which turns an unclamped negative remaining deadline (`deadlineMs - nowMs`) into a main-thread hang. Clamping `timeout_ms < 0` to `0` keeps `waitEventTimeout` strictly bounded: `<= 0` checks without blocking and `> 0` waits up to `timeoutMs` milliseconds (subject to OS scheduling).
- **Release HashLink's GC blocking barrier during the wait**:
  Bracket the wait with `hl_blocking(true)` and `hl_blocking(false)` (matching `delay` and `message_box`) so stop-the-world GC and other runtime threads never stall waiting for an idle main thread. Because `SDL_WaitEventTimeout` pumps SDL main-thread callbacks, also guard `FileDialogCallback` to temporarily balance `gc_blocking` (matching `libs/ui/ui_win.c`) if invoked on a registered blocking thread before allocating or invoking Haxe closures.
- **Optional native declaration (`@:dce @:hlNative("?sdl", "wait_event_timeout")`)**:
  Maps directly to `sdl_wait_event_timeout` in both HL bytecode and HL/C. Using `?sdl` and `@:dce` prevents unused imports from failing bytecode load on older `sdl.hdll` builds and lets callers check `hl.Api.isPrimLoaded(Sdl.waitEventTimeout)` if needed, instead of silently returning `false` in 0 ms and causing a busy-spin.

## Risks / Trade-offs

- **Unhandled SDL events can still wake `waitEventTimeout`** → `SDL_WaitEventTimeout(NULL, ...)` wakes on any SDL event in the queue, including types `event_loop` skips (`default: continue;`). Documented; the caller's follow-up `Sdl.processEvents` drains unhandled events before the next wait so the loop does not spin.
- **OS scheduler wakeup jitter** → Actual wait duration may exceed `timeoutMs` depending on kernel timers and system load. Documented as expected OS behavior; tests use tolerant bounds rather than millisecond-exact assertions.
- **Main-thread affinity and platform pause behavior** → Because `SDL_WaitEventTimeout` may call `SDL_PumpEvents`, it must only be called on the thread that initialized the video subsystem. On Android, SDL's default `SDL_ANDROID_BLOCK_ON_PAUSE=1` blocks inside the event pump while backgrounded until resume (potentially exceeding `timeoutMs`, including `0`); apps that require non-blocking pumps in the background must set `SDL_ANDROID_BLOCK_ON_PAUSE` to `"0"` before `Sdl.init()`. Documented in `libs/sdl/sdl/Sdl.hx` and `libs/sdl/README.md`.
- **Queue preservation vs `processEvents` dispatch** → `waitEventTimeout` preserves every queued SDL event untouched in FIFO order; `processEvents` then applies its established dispatch rules (skipping unsupported SDL events, and after a handler returns `true` for `Quit`, forwarding only trailing `AppTerminating` and returning `false`). Documented explicitly in both the spec and public docs.
