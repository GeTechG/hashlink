hlsdl
=====

HLSDL is a SDL3 backend for HashLink
Read https://www.libsdl.org/ for more information on SDL

In order to compile on Windows, download the Development Libraries from SDL3 and unzip them into the hashlink/include/sdl directory, so you have the directories hashlink/include/sdl/include and hashlink/include/sdl/lib available.

Also make sure that SDL3.dll is in your PATH.

Event waiting
-------------

`sdl.Sdl.waitEventTimeout(timeoutMs)` wraps SDL3's `SDL_WaitEventTimeout` for bounded event waiting:

- **Main thread only:** like `SDL_WaitEventTimeout` and `SDL_PumpEvents`, call it only on the thread that initialized the video subsystem.
- **Timeout handling:** `timeoutMs` is in milliseconds. Because `SDL_WaitEventTimeout` pumps platform events, return timing for any `timeoutMs` (including `<= 0`) depends on a non-blocking platform event pump (on Android, set `SDL_ANDROID_BLOCK_ON_PAUSE` to `"0"` before `Sdl.init()` if background calls must not pause until resume). Values `<= 0` skip waiting for new events after pumping (the binding never waits indefinitely); positive values wait until an SDL event is queued or the timeout elapses, subject to OS scheduling.
- **Queue preservation vs dispatch:** returning `true` leaves the waking event and any subsequent events untouched in SDL's queue (including SDL events ignored by `processEvents`). Follow up with `sdl.Sdl.processEvents` to drain the queue and dispatch handled events once in FIFO order under `processEvents`'s normal rules (if the handler accepts `Quit` by returning `true`, `processEvents` drains remaining events, forwards only trailing `AppTerminating`, and returns `false`).
- **Runtime threads:** the wait releases HashLink's blocking barrier so other runtime threads and garbage collection are not stalled while waiting.
- **Frame pacing:** `waitEventTimeout` only performs the bounded wait; frame rate and render-skip policies remain with the calling application.
