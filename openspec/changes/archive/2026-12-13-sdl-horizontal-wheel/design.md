## Context

The SDL event loop writes directly into the Haxe `Event` object that `processEvents` reuses across callbacks. The C and Haxe field layouts must agree.

## Decisions

- Use the reserved `__unused` slot between `value` and the window ID for `wheelDeltaX`. A Haxe `Single` and a native `float` occupy the same 32-bit slot as the old integer. This preserves the offsets of the window ID and trailing pointers as well as the size of the object.
- Assign both axes for every wheel event. Use the same sign for both axes, reversing both when SDL reports a flipped event.
- Push synthetic SDL wheel events into the SDL queue and assert the callback values with both bindings built from this revision.

## Risks / Trade-offs

Source that names `__unused` must remove that dependency. Old bytecode with a new native library may read the float bit pattern through `__unused`. An older native library leaves the horizontal field untouched. Compile with the matching Haxe SDL binding and build and deploy its matching native library for horizontal data.
