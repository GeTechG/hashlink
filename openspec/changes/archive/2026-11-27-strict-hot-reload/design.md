# Design

## Context

`hl_module_patch` currently matches type metadata after preparing shared globals and compiling changed functions. It logs named layout mismatches and can still complete the patch. `sys_check_reload` reports a boolean and uses the watched file's timestamp.

## Decisions

- Expose `@:hlNative("std", "sys_check_reload_strict")` as a separate primitive. Append its callback to the runtime setup table and route both entry points through the same loader and patcher.
- Read the chosen path on each strict request so different candidates with the same file timestamp can be submitted. Use the existing function comparison for compatible candidates and remember the exact bytes of the last strict patch. A successful legacy patch clears that cache. Keep polling by timestamp on the legacy path.
- Compare the candidate's named types against the live module before allocating any shared slots or touching its JIT context. Match each named type by kind and name exactly once. Use the type hashes required for aliasing and compare actual layouts and signatures structurally. Queue type pairs on the heap and memoize them for the full pass. This handles recursive types and compares shared subtypes once without growing the native stack.
- Serialize reload requests through the end of entry-point execution and cache update. A nested request receives the load error. Retain the final cached file through process shutdown.
- Resolve a strict candidate's required natives before sharing globals and return a load error if resolution fails.
- Hash string and byte literal lengths and payloads, including data after embedded zero bytes. Use the same length-aware hash for string constants represented by globals.
- Require a restart when a legacy patch changed the named layout baseline or when a different candidate follows a patch that added functions outside the startup function table. The patcher can only replace functions in that table.
- Return restart-required for a refusal, including a candidate that exceeds the patcher's limits. Free any refused candidate using the existing ownership rules. A candidate that reaches commit uses the existing behavior for exceptions during entry-point type registration.

## Risks / Trade-offs

A body change can introduce or remove a named type through compiler reachability. The strict operation requires a restart in that case. The host calls strict reload when it has a candidate to submit, so it can avoid repeated reads while idle.
