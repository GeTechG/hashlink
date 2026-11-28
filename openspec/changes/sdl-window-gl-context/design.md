# Design

## Context

Each OpenGL `Window` creates a context and destroys it when the window is destroyed. The current native `win_render_to` forwards a window and context to SDL and discards the result.

## Goals

Expose a checked bind on the main thread. Let the caller use the same context on compatible window surfaces and verify the return to the source surface.

## Decisions

- Add a Boolean native alongside the existing Void native to preserve the legacy binding and its signature. Forward the Boolean result of `SDL_GL_MakeCurrent` and reject missing handles before the SDL call.
- Read the context directly from the source window for each bind. Window destruction continues to use the context the window created.
- Document the checked return, context ownership, and how to restore the source surface on the public method.

## Platform behavior

SDL and the underlying graphics driver determine whether a window and context are compatible. A caller can check the bind result before rendering or presenting a frame.
