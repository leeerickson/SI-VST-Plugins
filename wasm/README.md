# App modules (WebAssembly)

The Audio Fixer and Mid Verb are also built as small WebAssembly modules, so the Recital Show Player runs exactly the same processing as the VST3/CLAP plugins, and gets a new version of an effect without needing an app update.

- `si-audio-fixer.wasm` and `si-mid-verb.wasm` are built from the plugins' own DSP code (`common/AudioFixerDSP.hpp`, `common/MidVerbDSP.hpp`) and the shared parameter glide and bypass (`common/PluginExtras.hpp`).
- CI builds and tests them on every push. A release (tag or the "Publish release" button) attaches both files to the GitHub release, under those exact names. The Show Player looks at the latest release for them.
- The module's version is the suite version in `common/Version.hpp`. Raise it for a new release, as for the plugins.

Build locally: `wasm/build.sh` (or `make wasm`, which also runs `test/test_wasm.js`). It needs clang with the wasm32 target and wasi-libc + libc++ for wasm32. On Ubuntu 24.04: `apt-get install clang lld wasi-libc libc++-18-dev-wasm32 libc++abi-18-dev-wasm32 libclang-rt-18-dev-wasm32`.

## Module interface (version 1)

A module is one `.wasm` file with no other files. Its only imports are `wasi_snapshot_preview1.fd_close`, `fd_seek` and `fd_write` (used only if it aborts), which a host can stub with functions that return 0. With the `_initialize` export called first, each instance holds one copy of the effect.

| Export | What it does |
|---|---|
| `si_abi()` | Interface version, now 1. A host refuses a module whose version it doesn't know. |
| `si_id()`, `si_name()`, `si_version()` | Pointers to C strings: `si.audiofixer` / `si.midverb`, the display name, and the version (`1.10.0`). |
| `si_param_count()` | Number of parameters: the plugin's, with the same numbers, ranges and defaults. |
| `si_param_name(i)`, `si_param_symbol(i)`, `si_param_unit(i)` | C strings. Hosts should find parameters by symbol, not number. |
| `si_param_min(i)`, `si_param_max(i)`, `si_param_def(i)` | Range and default. |
| `si_param_flags(i)` | 1 log scale, 2 on/off, 4 meter (read only), 8 whole numbers. |
| `si_init(sampleRate)` | Start, or restart at a new rate. Parameter values are kept. |
| `si_set(i, value)` | Set a parameter. It glides there over about 25 ms, like the plugin. Clamped to the range; NaN means the default. |
| `si_get(i)` | A parameter's value, or a meter's latest reading. |
| `si_bypass(on)` | The plugin's click-free bypass (20 ms crossfade). |
| `si_reset()` | Clear the effect's memory (tails, envelopes). |
| `si_in(ch)`, `si_out(ch)` | Pointers to the input and output buffers for channel 0 (left) and 1 (right), `si_max_block()` samples each. |
| `si_process(n)` | Process `n` samples (at most `si_max_block()`, 1024) from the input buffers into the output buffers. |
| `si_latency()` | Samples of delay the effect adds (0 for both). |

WebAssembly can't switch on flush-to-zero the way the plugins do, so the module adds a hiss about 360 dB down to the input, which keeps the filters out of slow denormal numbers as a tail dies away.

Adding parameters: append them, as the plugins do, so hosts keep working. Changing what an existing export means needs a new interface version.
