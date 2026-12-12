## ADDED Requirements

### Requirement: Drawable metrics changes reach Haxe
`sdl.Sdl.processEvents` SHALL deliver SDL's window pixel-size and display-scale change notifications as `WindowState` events with the affected `windowId` and respective state `PixelSizeChanged` (13) or `DisplayScaleChanged` (14).

#### Scenario: Native window resize
- **WHEN** SDL sends a window pixel-size change after a native resize
- **THEN** the handler receives `WindowState` with `PixelSizeChanged` for the affected window

#### Scenario: Display scale changes at a fixed logical size
- **WHEN** SDL sends a window display-scale change without a logical resize
- **THEN** the handler receives `WindowState` with `DisplayScaleChanged` for the affected window
