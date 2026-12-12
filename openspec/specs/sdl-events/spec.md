# sdl-events Specification

## Purpose
Which SDL events reach Haxe through `sdl.Sdl.processEvents`, and with which `sdl.Event.EventType`.

## Requirements

### Requirement: Application lifecycle events reach Haxe
`sdl.Sdl.processEvents` SHALL deliver each application lifecycle event SDL sends once to its handler, in the order SDL sent it relative to the other events, by a later `processEvents` call on the polling thread, not from inside SDL's call. The `sdl.Event.EventType` of each is given by the requirement *Lifecycle event types*.

#### Scenario: Android app sent to the background and back
- **WHEN** an Android app polls events with `processEvents` and the user presses HOME, then returns to the app
- **THEN** the handler receives `AppWillEnterBackground`, `AppDidEnterBackground`, `AppWillEnterForeground` and `AppDidEnterForeground`, in that order

#### Scenario: Android app that does not block on pause
- **WHEN** the app sets the hint `SDL_ANDROID_BLOCK_ON_PAUSE` to `0` before `sdl.Sdl.init`, the user presses HOME and later returns
- **THEN** the handler receives `AppWillEnterBackground` and `AppDidEnterBackground` while the app is in the background, and `AppWillEnterForeground` and `AppDidEnterForeground` after it returns

#### Scenario: The OS ends the app
- **WHEN** SDL sends `SDL_EVENT_QUIT` followed by `SDL_EVENT_TERMINATING` (Android `onDestroy`) and the handler returns `true` for `Quit`
- **THEN** the same `processEvents` call hands `AppTerminating` to the handler after `Quit`, then returns `false`

#### Scenario: Platform without lifecycle events
- **WHEN** the platform's SDL never sends application lifecycle events (a desktop)
- **THEN** `processEvents` delivers the same events as before

### Requirement: Render device reset reaches Haxe
`sdl.Sdl.processEvents` SHALL deliver `SDL_EVENT_RENDER_DEVICE_RESET` to its handler as `RenderDeviceReset` (700), with `windowId` set to the event's window ID (`0` when SDL names no window), so that a game learns its graphics context was recreated and its GPU resources are gone.

#### Scenario: EGL context recreated on return from background
- **WHEN** SDL on Android cannot restore the old EGL context on return from the background, creates a new one and queues `SDL_EVENT_RENDER_DEVICE_RESET`
- **THEN** the handler receives an event of type `RenderDeviceReset` whose `windowId` is that window's ID

### Requirement: Lifecycle event types
Each SDL application lifecycle event SHALL reach the handler with its own `sdl.Event.EventType`: `SDL_EVENT_TERMINATING` as `AppTerminating` (600), `SDL_EVENT_LOW_MEMORY` as `AppLowMemory` (601), `SDL_EVENT_WILL_ENTER_BACKGROUND` as `AppWillEnterBackground` (602), `SDL_EVENT_DID_ENTER_BACKGROUND` as `AppDidEnterBackground` (603), `SDL_EVENT_WILL_ENTER_FOREGROUND` as `AppWillEnterForeground` (604), `SDL_EVENT_DID_ENTER_FOREGROUND` as `AppDidEnterForeground` (605).

#### Scenario: Low memory
- **WHEN** SDL sends `SDL_EVENT_LOW_MEMORY`
- **THEN** the handler receives an event of type `AppLowMemory`, whose value is 601

### Requirement: Drawable metrics changes reach Haxe
`sdl.Sdl.processEvents` SHALL deliver SDL's window pixel-size and display-scale change notifications as `WindowState` events with the affected `windowId` and respective state `PixelSizeChanged` (13) or `DisplayScaleChanged` (14).

#### Scenario: Native window resize
- **WHEN** SDL sends a window pixel-size change after a native resize
- **THEN** the handler receives `WindowState` with `PixelSizeChanged` for the affected window

#### Scenario: Display scale changes at a fixed logical size
- **WHEN** SDL sends a window display-scale change without a logical resize
- **THEN** the handler receives `WindowState` with `DisplayScaleChanged` for the affected window

### Requirement: Mouse wheel events deliver both scroll axes
With matching Haxe and native SDL bindings, `sdl.Sdl.processEvents` SHALL deliver SDL wheel input as `MouseWheel`, with independent fractional horizontal `wheelDeltaX` and vertical `wheelDelta`, the event's `windowId`, and its pointer coordinates in `mouseX` and `mouseY` truncated to integers.

#### Scenario: Horizontal or vertical movement alone
- **WHEN** SDL reports movement on one axis and zero on the other
- **THEN** the handler receives the fractional movement on the active axis and zero on the inactive axis, regardless of the previous event

#### Scenario: Combined horizontal and vertical movement
- **WHEN** SDL reports signed fractional movement on both axes with normal wheel direction
- **THEN** the handler receives both deltas with their original signs

#### Scenario: Flipped wheel direction
- **WHEN** SDL marks a wheel event as flipped
- **THEN** the handler receives the negated horizontal and vertical deltas with the event's pointer coordinates and window ID
