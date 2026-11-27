# Design

## Context

`hl_module_patch` currently matches type metadata after preparing shared globals and compiling changed functions. It logs named layout mismatches and can still complete the patch. `sys_check_reload` reports a boolean and uses the watched file's timestamp.

## Decisions

- Expose `@:hlNative("std", "sys_check_reload_strict")` as a separate primitive. Append its callback to the runtime setup table and route both entry points through the same loader and patcher.
- Read the chosen path on each strict request and use the existing function comparison to detect an unchanged candidate. This also lets a host submit different candidates with the same file timestamp. Keep polling by timestamp on the legacy path.
- Compare the candidate's named types against the live module before allocating any shared slots or touching its JIT context. Match types by kind and name. Use the same type hashes that drive the patcher's type aliasing, with explicit checks for class metadata such as superclass identity and prototype slots that the hashes omit.
- Return restart-required for a refusal, including a candidate that exceeds the patcher's limits. Free any refused candidate using the existing ownership rules. A candidate that reaches commit uses the existing behavior for exceptions during entry-point type registration.

## Risks / Trade-offs

A body change can introduce or remove a named type through compiler reachability. The strict operation requires a restart in that case. The host calls strict reload when it has a candidate to submit, so it can avoid repeated reads while idle.
