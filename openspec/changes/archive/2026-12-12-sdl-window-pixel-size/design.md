## Context

The existing size properties query SDL in window coordinates. Window events already carry a window ID and a state that lets callers decide which metrics to refresh.

## Goals

Expose an exact pixel size and independent notifications for pixel size and display scale through the existing Haxe SDL API.

## Decisions

- Implement `Window.getSizeInPixels()` with a single call to `SDL_GetWindowSizeInPixels` and return both dimensions together. Return `null` if the window is closed, the SDL query fails, or the optional primitive is missing at runtime.
- Append `PixelSizeChanged` and `DisplayScaleChanged` to `WindowStateChange`. Use the existing window event path and window ID. The events let callers query fresh metrics without adding fields to the Event layout.

## Verification

Exercise a window resize using SDL's offscreen video driver and check that Haxe receives both logical and pixel-size notifications with the window ID. Compare the reported dimensions to SDL and check the failure result after destroying the window.
