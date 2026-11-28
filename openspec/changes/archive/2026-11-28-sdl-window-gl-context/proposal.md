# Proposal

## Why

A retained UI needs to draw into multiple native windows using the textures and other resources it already owns. The existing window API gives callers no way to check whether SDL bound an existing context to another window.

## What Changes

- Add `Window.renderToWithContext(source):Bool` to bind a source window's OpenGL context to the receiving window and report success.
- Keep context ownership with the source window. The caller can use the same checked operation to bind the context back to its own surface.

## Capabilities

### New Capabilities

### Modified Capabilities

- `sdl-window` gains checked OpenGL context binding across compatible windows.

## Impact

The change adds a Haxe window method and an SDL native binding. Existing callers can continue to use `Window.renderTo()` with its original signature and behavior.
