## Why

SDL tracks window coordinates, drawable pixels and display scale separately. Hosts need the exact drawable dimensions for rendering and a notification whenever either pixel dimensions or display scale changes.

## What Changes

- Add a checked drawable-size query to `sdl.Window`.
- Expose window pixel-size and display-scale changes through the existing window-state event interface.

## Capabilities

### New Capabilities

### Modified Capabilities

- `sdl-window` gains a drawable-pixel-size query.
- `sdl-events` gains drawable-size and display-scale notifications.

## Impact

The changes extend the native SDL binding and the Haxe window and event APIs. The existing requirements for logical size, display scale and window-state events still apply.
