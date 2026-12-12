## 1. Mouse wheel dispatch

- [ ] 1.1 Expose and document `Event.wheelDeltaX` in the reserved slot and populate both axes in the native wheel path. Check the Haxe and C declarations for matching field order and widths.
- [ ] 1.2 Verify both axes, flipped direction, inactive-axis reset, pointer coordinates and window routing with `bash other/tests/sdl-mouse-wheel.sh` against matching builds.

## Workflow follow-up

- Publish the landed HashLink pin on SPR-860.
