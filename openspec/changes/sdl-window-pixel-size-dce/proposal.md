# Proposal

## Why

Unused drawable-size queries increase bytecode size even when applications do not use the API.

## What Changes

- Allow dead-code elimination of the drawable-size method and its optional native import when unused, while preserving calls and results.

## Capabilities

### New Capabilities

### Modified Capabilities

- `sdl-window`: specify retention of the drawable-size query in compiled programs.

## Impact

The SDL Haxe window binding changes; native exports and event layout remain unchanged. Reflection-only users must explicitly retain the method.
