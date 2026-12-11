# sdl-gl Specification

## Purpose
How `sdl.GL` loads OpenGL entry points on desktop contexts, handles optional OpenGL 4.2/4.3 calls, reports runtime indirect-draw support, checks framebuffer completeness, and deletes shader programs.

## Requirements

### Requirement: Optional OpenGL 4.2/4.3 desktop imports
`sdl.GL.init()` SHALL succeed on desktop OpenGL 3.3 Core contexts even when the ten OpenGL 4.2/4.3 entry points (`glMemoryBarrier`, `glBindImageTexture`, `glTexStorage2D`, `glTexStorage3D`, `glDispatchCompute`, `glGetProgramResourceIndex`, `glShaderStorageBlockBinding`, `glMultiDrawElementsIndirect`, `glDebugMessageCallback`, `glDebugMessageControl`) are not resolved by the driver.

#### Scenario: Strict OpenGL 3.3 Core initialization
- **WHEN** a desktop OpenGL 3.3 Core context is current and `SDL_GL_GetProcAddress` returns `NULL` for the ten OpenGL 4.2/4.3 symbols
- **THEN** `sdl.GL.init()` returns `true` and window creation succeeds without crashing

#### Scenario: OpenGL 4.3+ initialization
- **WHEN** a desktop OpenGL 4.3 or newer context resolves the optional symbols
- **THEN** `sdl.GL.init()` returns `true` and the optional `sdl.GL` methods invoke the resolved driver entry points normally

### Requirement: Missing optional entry point error handling
Calling any of the eight direct optional OpenGL 4.2/4.3 wrappers (`memoryBarrier`, `bindImageTexture`, `texStorage2D`, `texStorage3D`, `dispatchCompute`, `getProgramResourceIndex`, `shaderStorageBlockBinding`, `multiDrawElementsIndirect`) when its entry point is unresolved SHALL raise a runtime error (`"function not resolved"`) instead of dereferencing a null pointer.

#### Scenario: Direct optional wrapper called without driver support
- **WHEN** any of the eight direct optional wrappers is called while its OpenGL symbol resolves to `NULL`
- **THEN** the call raises a HashLink error with message `"function not resolved"` and does not crash the process

#### Scenario: Debug output toggled without driver support
- **WHEN** `sdl.GL.setDebug(true)` or `sdl.GL.setDebug(false)` is called while `glDebugMessageCallback` or `glDebugMessageControl` is unresolved
- **THEN** the call returns `false` without dereferencing a null pointer or leaving a GL error

### Requirement: Runtime indirect-draw capability check
`sdl.GL.getConfigParameter(0)` SHALL report at runtime whether `glMultiDrawElementsIndirect` resolved for the active desktop context.

#### Scenario: Indirect draw unavailable at runtime
- **WHEN** `glMultiDrawElementsIndirect` did not resolve on the active desktop context and the caller queries `sdl.GL.getConfigParameter(0)`
- **THEN** the call returns `0`

#### Scenario: Indirect draw available at runtime
- **WHEN** `glMultiDrawElementsIndirect` resolved on the active desktop context and the caller queries `sdl.GL.getConfigParameter(0)`
- **THEN** the call returns `1`

#### Scenario: Switching between contexts with different support
- **WHEN** two live desktop contexts have different availability for optional GL 4.2/4.3 symbols and the caller switches between them via `Window.renderTo()` or `Window.renderToWithContext()` without calling `GL.init()` again
- **THEN** `getConfigParameter(0)`, `setDebug`, and optional wrappers reflect the newly current context rather than stale pointers from the previous context

### Requirement: Framebuffer completeness check
`sdl.GL.checkFramebufferStatus(target)` SHALL invoke `glCheckFramebufferStatus(target)` and return the OpenGL framebuffer status enum for the bound framebuffer.

#### Scenario: Complete framebuffer
- **WHEN** a framebuffer with a valid color attachment (or the default framebuffer) is bound and `sdl.GL.checkFramebufferStatus(GL.FRAMEBUFFER)` is called
- **THEN** it returns `GL.FRAMEBUFFER_COMPLETE`

#### Scenario: Incomplete framebuffer
- **WHEN** an empty framebuffer with no attachments is bound and `sdl.GL.checkFramebufferStatus(GL.FRAMEBUFFER)` is called
- **THEN** it returns a non-complete status such as `GL.FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT`

#### Scenario: Bytecode startup with an older SDL library
- **WHEN** bytecode compiled against the updated `sdl.GL` starts with an older `sdl.hdll` that does not export `gl_check_framebuffer_status`
- **THEN** startup succeeds as long as `checkFramebufferStatus` is not called

### Requirement: Shader program deletion
`sdl.GL.deleteProgram(p)` SHALL delete the shader program object `p` via `glDeleteProgram` and safely ignore `null`.

#### Scenario: Delete a created program
- **WHEN** the caller creates a program with `sdl.GL.createProgram()` and passes it to `sdl.GL.deleteProgram(p)`
- **THEN** the program is deleted without producing a GL error

#### Scenario: Delete a null program handle
- **WHEN** the caller passes `null` to `sdl.GL.deleteProgram(null)`
- **THEN** the call returns safely without crashing or producing a GL error
