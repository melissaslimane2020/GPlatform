# VerifyPhase7RegressionGuards.cmake

The root CMake project registers `GPlatform.Phase7RegressionGuards` when `GPLATFORM_BUILD_TESTS=ON`.

The guard checks the six-column test ownership CSV, existing unique Level-owned source paths, 40-character Git blob IDs, and the conservative `not_runtime_verified` state. It compares inventory paths one-to-one with discovered Level C++ test paths, verifies required evidence documents, and rejects automatic/external workflow triggers while requiring `workflow_dispatch`.

Run directly with:

```powershell
cmake -DREPOSITORY_ROOT=<absolute-checkout-path> -P cmake/VerifyPhase7RegressionGuards.cmake
```

This is static repository validation. It does not compile product code, prove that every source is registered with CTest, execute tests, or assess security assertion quality. Never change `not_runtime_verified` to a passing state based on source inspection or this guard; actual execution evidence is required.
