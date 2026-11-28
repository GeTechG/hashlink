# SDL window delta

## ADDED Requirements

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
