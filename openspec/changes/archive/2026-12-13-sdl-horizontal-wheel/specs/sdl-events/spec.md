## ADDED Requirements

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
