# Proposal

## Why

HashLink can report a successful hot reload when a class layout changed and existing objects still run the old methods. A host needs a result it can use to choose between patching the running VM and restarting it.

## What Changes

- Add an opt-in native operation that distinguishes an applied patch, an unchanged candidate, a candidate that requires a restart, and a load error.
- Check live type layouts before modifying shared globals or replacing functions.
- Exercise swapped fields and a subsequent body patch against the same live instance.

## Capabilities

### New Capabilities

- `hot-reload` covers caller-visible strict patch results and layout compatibility.

## Impact

The HashLink VM, its standard native primitives, and the CMake hot reload regression fixtures gain a strict reload path. Existing programs can continue to call `hl.Api.checkReload()`.
