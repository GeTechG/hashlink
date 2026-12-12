## ADDED Requirements

### Requirement: Drawable size query elimination
Haxe dead-code elimination SHALL omit the drawable-size query and its native import when neither is reachable.

#### Scenario: Unused query
- **WHEN** a program uses the SDL window binding but does not reach the drawable-size query
- **THEN** its compiled bytecode contains neither the query method nor its native import

#### Scenario: Called query
- **WHEN** a program calls the drawable-size query
- **THEN** its compiled bytecode retains the method and optional native import
