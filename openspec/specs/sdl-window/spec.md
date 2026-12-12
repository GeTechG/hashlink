# sdl-window Specification

## Purpose
What `sdl.Window` reports about the window, and the SDL 3 names of the hints in `sdl.SDLHint` that act on it.

## Requirements

### Requirement: Window safe area
`sdl.Window.getSafeArea()` SHALL return the rectangle of the window that SDL reports as not covered by a display cutout or system UI (`SDL_GetWindowSafeArea`), as `{ x, y, width, height }` in the window's coordinates — the units of `sdl.Window.width` and `height`. When nothing covers the window, or SDL cannot report the area, it SHALL return the whole window: `x = 0`, `y = 0`, `width = Window.width`, `height = Window.height`.

#### Scenario: Desktop window
- **WHEN** a program on a desktop opens a window and calls `getSafeArea()`
- **THEN** it gets `0, 0, width, height` of that window

#### Scenario: Android window under a camera cutout
- **WHEN** an Android app's window extends under the camera cutout or a system bar and the app calls `getSafeArea()`
- **THEN** the rectangle excludes the covered edge, and it stays inside `0, 0, width, height`

### Requirement: Orientation hint uses the SDL 3 name
`sdl.SDLHint.SDL_HINT_ORIENTATIONS` (in `sdl/Sdl.hx`) SHALL be `"SDL_ORIENTATIONS"`, the name SDL 3 reads, so that setting it through `sdl.Sdl.setHint` before the window is created restricts the orientations SDL allows.

#### Scenario: Hint set before the window
- **WHEN** a program calls `setHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight")` before creating its window
- **THEN** SDL sees the value under `SDL_ORIENTATIONS`

### Requirement: Checked OpenGL context binding

`target.renderToWithContext(source)` SHALL return whether the OpenGL context owned by `source` was made current for rendering to `target`.

#### Scenario: Render to another window

- **WHEN** the caller binds a live source window's OpenGL context to a compatible live target window
- **THEN** the call returns `true`, and rendering to the target can use resources already created in that context

#### Scenario: Restore the source surface

- **WHEN** the caller uses the source window as both receiver and argument after rendering to another window
- **THEN** the context becomes current on the source surface, and the call returns `true`

#### Scenario: Destroy the target

- **WHEN** the target window is destroyed after using a different window's context
- **THEN** the source can still bind and use its context

#### Scenario: Refuse an unusable window

- **WHEN** the target is closed or incompatible, or the source is absent, closed, or has no OpenGL context
- **THEN** the call returns `false`

#### Scenario: Restore the owner after an incompatible bind

- **WHEN** a bind to an incompatible target fails and the caller then binds the live source to its own surface
- **THEN** a successful source bind makes its context current and rendering can use its existing resources

#### Scenario: Run bytecode with an older SDL library

- **WHEN** the installed SDL library lacks the checked binding
- **THEN** the method returns `false`, and `renderTo()` remains available

### Requirement: Checked drawable pixel size
`sdl.Window.getSizeInPixels()` SHALL return the drawable client-area size as `{ width, height }` in pixels when the native query succeeds, or `null` when it cannot supply the size.

#### Scenario: Query a live drawable
- **WHEN** SDL can report the drawable dimensions of the window
- **THEN** the method returns exactly the pixel width and height SDL reported, including on a high-density display

#### Scenario: Pixel size is unavailable
- **WHEN** the window has been destroyed, SDL fails the query, or the loaded HashLink SDL library lacks the query
- **THEN** the method returns `null`

### Requirement: Drawable size query elimination
Haxe dead-code elimination SHALL omit the drawable-size query and its native import when neither is reachable.

#### Scenario: Unused query
- **WHEN** a program uses the SDL window binding but does not reach the drawable-size query
- **THEN** its compiled bytecode contains neither the query method nor its native import

#### Scenario: Called query
- **WHEN** a program calls the drawable-size query
- **THEN** its compiled bytecode retains the method and optional native import
