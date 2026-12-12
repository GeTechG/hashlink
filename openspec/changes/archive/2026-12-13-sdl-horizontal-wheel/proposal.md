## Why

SDL supplies horizontal and vertical scroll deltas. HashLink exposes only the vertical delta, so Haxe handlers lose horizontal wheel and trackpad input.

## What Changes

- Deliver fractional horizontal scroll in `Event.wheelDeltaX` alongside vertical scroll in `Event.wheelDelta`.
- Preserve window routing, pointer coordinates, and normalization of flipped scroll direction.
- **BREAKING** Replace the reserved public field `Event.__unused`. Use a matching Haxe SDL binding and native SDL library for horizontal scroll.

## Capabilities

### New Capabilities

### Modified Capabilities

- `sdl-events` gains independent scroll deltas for both axes.

## Impact

Haxe SDL consumers can read both axes from each `MouseWheel` callback.
