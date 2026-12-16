# System 43 — Direct3D 11 Render Core

This directory is the sole authoritative home of the GPlatform Direct3D 11 render-core implementation.

## Scope

- Direct3D 11 device and immediate/deferred-context ownership.
- DXGI presentation and swap-chain lifecycle.
- Render-core viewport and frame presentation.
- Runtime and scene rendering adapters.
- D3D11 video-frame presentation.

## Layout

- `include/GPlatform/Renderer/`: public D3D11 interfaces.
- `src/Renderer/`: implementation units.

## Authoritative sources

All System 43 implementation files are maintained here. The former top-level `include/GPlatform/Renderer/D3D11*` and `src/Renderer/D3D11*` locations are retired. Build integration that needs these files must reference this module.

## Build integration

The repository root CMake configuration references the moved viewport implementation from this directory. Public headers are rooted at this module's `include` directory; consumers should add that directory to their include search path.

## Ownership boundary

This module owns D3D11 device/render-core lifecycle, swap-chain and frame-presentation responsibilities. Higher-level rendering systems may consume its public interfaces but must not define competing D3D11 core implementations.
