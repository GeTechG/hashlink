# Tasks

## 1. Checked OpenGL window binding

- [ ] 1.1 Add and document the checked Haxe method and its Boolean native. Verify the SDL build and compile a Haxe caller that uses both the checked method and the legacy method.
- [ ] 1.2 Run a native Xvfb and Mesa probe that observes distinct output in the two windows, reads back the same GL resource after each switch, and checks restoration, target destruction, and rejected bindings.

## Workflow follow-up

- Verify the native probe against the scenarios, sync the main spec, and archive the change before the landing checks.
