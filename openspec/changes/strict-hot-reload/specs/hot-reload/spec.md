# Hot Reload

## Purpose

Lets hosts patch a running HashLink VM when its live type layouts are compatible and request a restart when those layouts change.

## ADDED Requirements

### Requirement: Strict reload reports the patch outcome

The VM SHALL expose strict hot reload as `std.sys_check_reload_strict` with an optional native path and an integer result.

#### Scenario: Compatible method body

- **WHEN** hot reload is enabled and the candidate changes a method body with a compatible layout
- **THEN** the operation returns `1` and existing objects use the new method body

#### Scenario: No patch needed

- **WHEN** an enabled VM receives a compatible candidate with no new method code to apply
- **THEN** the operation returns `0`

#### Scenario: Candidate cannot be loaded

- **WHEN** hot reload is disabled or the selected candidate is unreadable or invalid
- **THEN** the operation returns `-2`

#### Scenario: Selecting the candidate

- **WHEN** the caller passes a native path, including one whose timestamp matches the running file
- **THEN** the VM reads that candidate
- **WHEN** the caller passes null
- **THEN** the VM reads the original program path

### Requirement: An incompatible layout requires a restart

Strict reload SHALL refuse an incompatible layout before replacing live methods, writing live globals, or invoking the entry point.

#### Scenario: Swapped fields followed by a compatible patch

- **WHEN** the candidate swaps the order of two fields of the same type in a live class
- **THEN** the operation returns `-1` and the existing object still runs its original method
- **WHEN** the caller subsequently submits a compatible body patch
- **THEN** the operation returns `1` and that same object runs the new body

#### Scenario: Other changes to named layouts

- **WHEN** a candidate adds, removes, or changes a named class, struct, or enum layout
- **THEN** the operation returns `-1`

#### Scenario: The candidate cannot be patched

- **WHEN** a compatible candidate contains changes that the existing VM patcher refuses
- **THEN** the operation returns `-1`
