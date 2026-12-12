## ADDED Requirements

### Requirement: Checked drawable pixel size
`sdl.Window.getSizeInPixels()` SHALL return the drawable client-area size as `{ width, height }` in pixels when the native query succeeds, or `null` when it cannot supply the size.

#### Scenario: Query a live drawable
- **WHEN** SDL can report the drawable dimensions of the window
- **THEN** the method returns exactly the pixel width and height SDL reported, including on a high-density display

#### Scenario: Pixel size is unavailable
- **WHEN** the window has been destroyed, SDL fails the query, or the loaded HashLink SDL library lacks the query
- **THEN** the method returns `null`
