# Spec Delta

## ADDED Requirements

### Requirement: Bounded event waiting on the main thread
`sdl.Sdl.waitEventTimeout(timeoutMs)` SHALL pump events on the main thread and return `true` when an SDL event is available or `false` once the timeout elapses, subject to OS scheduling and a non-blocking platform event pump. Values of `timeoutMs` less than or equal to `0` SHALL skip waiting for new events after pumping; positive values SHALL bound the wait to `timeoutMs` milliseconds.

#### Scenario: Empty queue with zero or negative timeout
- **WHEN** the SDL event queue is empty on a non-blocking event pump and the main thread calls `waitEventTimeout(0)` or `waitEventTimeout(-1)`
- **THEN** the call skips waiting after pumping and returns `false`

#### Scenario: Empty queue with finite timeout
- **WHEN** the SDL event queue is empty on a non-blocking event pump and the main thread calls `waitEventTimeout` with a positive millisecond timeout and no event arrives
- **THEN** the call waits for the timeout (within OS scheduling tolerance) and returns `false`

#### Scenario: Event already queued
- **WHEN** an SDL event is already queued and the main thread calls `waitEventTimeout` with `0` or a positive timeout
- **THEN** the call returns `true` without waiting for the timeout to expire

#### Scenario: Early wakeup when an event arrives
- **WHEN** the main thread is waiting in `waitEventTimeout` with a positive timeout and an event is posted before the timeout expires
- **THEN** the call wakes early and returns `true`

#### Scenario: Android pause handling
- **WHEN** an Android app needs bounded waits while backgrounded without blocking inside SDL's event pump
- **THEN** the app sets `SDL_ANDROID_BLOCK_ON_PAUSE` to `0` before `sdl.Sdl.init`; otherwise SDL's default pause handling may hold the event pump until resume

### Requirement: Event waiting preserves queue order and single delivery
`sdl.Sdl.waitEventTimeout` SHALL leave waking and subsequent queued events in SDL's queue without dropping or reordering them, so that `sdl.Sdl.processEvents` dispatches them once in FIFO order according to its existing rules across window, input, and quit events.

#### Scenario: Sequence of window, input, and quit events when Quit is not accepted
- **WHEN** window, input, and quit events are queued before or during `waitEventTimeout` and the caller invokes `processEvents` with a handler that does not accept `Quit` (returns `false`)
- **THEN** `processEvents` delivers each handled event once in FIFO order, returns `true`, and a subsequent `processEvents` call receives no duplicates

#### Scenario: Polling immediately after a timed-out wait
- **WHEN** `waitEventTimeout` returns `false` after timing out on an empty queue and an event is then posted before `processEvents`
- **THEN** the immediately following `processEvents` call delivers that event without requiring an extra poll pass

#### Scenario: Accepted Quit handling in processEvents remains unchanged
- **WHEN** `waitEventTimeout` wakes on a sequence containing `Quit` followed by another event and `AppTerminating`, and the `processEvents` handler returns `true` for `Quit`
- **THEN** `processEvents` delivers events up to `Quit`, skips subsequent non-`AppTerminating` events, delivers `AppTerminating`, returns `false`, and leaves the queue empty

### Requirement: Event waiting does not block other runtime threads
`sdl.Sdl.waitEventTimeout` SHALL allow other HashLink runtime threads and stop-the-world garbage collection to make progress while the main thread is waiting for events.

#### Scenario: Worker thread runs garbage collection during a wait
- **WHEN** the main thread is blocked in `waitEventTimeout` with a long timeout and a background HashLink thread allocates and triggers garbage collection before posting a waking event
- **THEN** the background thread completes garbage collection and wakes the main thread before the timeout elapses
