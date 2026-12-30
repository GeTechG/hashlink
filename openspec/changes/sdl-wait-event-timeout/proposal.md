# Proposal

## Why

HashLink's SDL3 binding exposes only non-blocking polling (`Sdl.processEvents`) and fixed sleeping (`Sdl.delay`), forcing applications that skip buffer swaps in idle windows to either busy-poll or sleep blindly and add input latency. Exposing bounded event waiting via `SDL_WaitEventTimeout` lets a main loop sleep efficiently until an event arrives or its next update deadline is reached.

## What Changes

- Add `sdl.Sdl.waitEventTimeout(timeoutMs:Int):Bool` backed by SDL3 `SDL_WaitEventTimeout`, keeping waking and subsequent events queued for `Sdl.processEvents` to deliver once in queue order.
- Allow dead-code elimination and optional native binding (`?sdl`) for `waitEventTimeout` while keeping HL/C compatibility.
- Release HashLink's runtime thread blocking barrier during the wait so other runtime threads and garbage collection are not held up.
- Document main-thread constraints, millisecond timeout handling (including non-positive values and OS scheduling granularity), and caller-owned frame pacing in `libs/sdl/sdl/Sdl.hx` and `libs/sdl/README.md`.
- Add a native SDL3 test suite exercising empty queues, zero/negative/finite timeouts, already-queued events, early wakeup, combined window/input/quit ordering with `Sdl.processEvents`, concurrent runtime thread execution, and both HL bytecode and HL/C builds.

## Capabilities

### New Capabilities

### Modified Capabilities

- `sdl-events`: add bounded main-thread event waiting (`sdl.Sdl.waitEventTimeout`) that preserves event ordering and single delivery through `sdl.Sdl.processEvents` without blocking other runtime threads.

## Impact

- Public Haxe API addition in `libs/sdl/sdl/Sdl.hx` and native export `wait_event_timeout` in `libs/sdl/sdl.c`.
- Existing `sdl.Sdl.processEvents` behavior and `sdl.Event` layout remain unchanged.
- Documentation updated in `libs/sdl/README.md` and `libs/sdl/sdl/Sdl.hx`; native verification scripts added under `other/tests/`.
