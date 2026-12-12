## 1. Drawable size and notifications

- [x] 1.1 Add the checked query and document the result on `Window.getSizeInPixels()`. Build the SDL library and verify that Haxe returns the SDL dimensions and reports a closed window as unavailable.
- [x] 1.2 Append both window-state notifications in C and Haxe. Run `SdlWindowPixelSize` with SDL's offscreen video driver to verify native resize delivery and check the display-scale mapping independently of logical resize.

## Workflow follow-up

- Publish the landed HashLink commit on SPR-860.
