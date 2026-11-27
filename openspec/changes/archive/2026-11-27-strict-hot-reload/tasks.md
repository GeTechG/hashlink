# Tasks

## 1. Strict hot reload

- [x] 1.1 Expose the strict result through the runtime callback and native primitive. Check all return values and the native path handling with the reload fixtures.
- [x] 1.2 Check named layouts before sharing live state. Verify that the swapped-fields candidate leaves the same object, globals, and GC roots intact and that a compatible candidate applies afterward.
- [x] 1.3 Register the strict fixtures with CMake and run them alongside the legacy `reload.hl` test with CTest.

## Workflow follow-up

- Verify the implementation against the spec, sync the spec, archive the change, and run the repository review and checks.
