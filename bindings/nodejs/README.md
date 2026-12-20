# Node.js binding

This Windows x64 binding requires an ABI 4 native library; ABI 3 is rejected before other native functions are bound. Set `MAA_WS_LIB` to the DLL path. PipeWire targets and caching are temporarily unavailable in this binding.

CI uses `python -BI ../../scripts/install-node-deps.py` from this directory. It unpacks dependencies with scripts disabled, checks installed packages (including transitive dependencies and implicit `binding.gyp` builds), then runs `npm rebuild koffi --strict-allow-scripts`. Approval applies to the direct registry package `koffi` by name, including future compatible versions. This project policy does not apply to downstream consumers.

Create a `Manager` with one `CaptureOptions` object: `{target, methods?, policy?}`. Top-level cache flags are rejected. Policy durations are nanoseconds, zero means unlimited, and integers outside JavaScript's safe integer range must be passed as `bigint`. `maxNativeSampleAgeNs` is reserved for future support and nonzero requests are rejected. `framepoolCache`, `dxgiCache`, `strictBackground`, `freshOnly` and `diagnostics` are policy flags; `pipewireCache` is currently unavailable. Frame samples expose `protected_content_status`: 0 unknown, 1 not reported masked, 2 masked. Unknown native encodings map to 0.

Run `npm test` with an ABI 4 DLL. Set `MAA_WS_ABI3_LIB` to an actual ABI 3 DLL and run `node test-abi3.js` to test rejection independently; the main test also checks it when the variable is set. Run `npm run typecheck` for TypeScript checks.
