# Molt runtime measurements

## Shipping remeasured (2026-12-24)

Calls into UE were measured again in a packaged Shipping build. BenchRead, which reads the same Actor's position 128 times, went from 0.967 µs to 0.606 µs in Molt. C++ took 0.114 µs in the same run, so Molt took about 5.3 times as long. BenchCall and BenchMath did not change from the 2026-12-13 values.

Microseconds per function call.

| Build | Implementation | BenchCall | BenchMath | BenchRead |
|---|---|---:|---:|---:|
| Shipping | C++ | 0.035 | 1.513 | 0.114 |
| Shipping | Molt wasm2c | 0.113 | 1.601 | 0.606 |

Nanoseconds per single call, by the way the call reaches UE. Each function repeats the call 128 times and the time is divided by 128. The C++ column is the same work written in C++.

| Kind of call | Molt | C++ |
|---|---:|---:|
| Generated UE function `get_actor_location()` | 4.7 | 0.9 |
| Hand-written entry `location()` | 4.8 | 0.9 |
| Hand-written entry `is_valid()` | 2.4 | — |
| Dedicated host function (`MLT_HOST`) | 5.2 to 6.6 | 0.9 |
| Reading a prop | 7.3 | 0.6 |
| Writing a prop | 7.0 | 0.7 |

Conditions:

- The same PC as on 2026-12-13, UE 5.9, packaged Win64 Shipping
- The game thread was pinned to one logical CPU, and each value is the median of five launches
- Each launch recorded 15 batches after 3 warm-up batches, and the median of those is the launch value
- The power plan capped the CPU during the run
- Editor and Development were not remeasured

The Shipping Molt row in the 2026-12-13 table below comes from the version before this remeasurement. The per-launch records of this section, and the functions behind the rows from `location()` down, are not part of the bundled benchmark.

## Follow-up measurements (2026-12-13)

Microseconds per function call, lower is better. Editor runs in Development Editor with `-game`. Development and Shipping are packaged builds. BenchMath covers 512 updates and BenchRead covers 128 reads. Development and Shipping Molt values use the version that calls UE functions directly. Editor Molt values come from the version before direct calls; the direct-call version was not measured in Editor.

| Build | Implementation | BenchCall | BenchMath | BenchRead |
|---|---|---:|---:|---:|
| Editor | C++ | 0.409 | 1.903 | 0.617 |
| Editor | Blueprint | 0.502 | 160.756 | 51.783 |
| Editor | Molt dev | 0.675 | 3.982 | 15.886 |
| Editor | Molt release | 0.617 | 2.117 | 14.797 |
| Development | C++ | 0.165 | 1.641 | 0.243 |
| Development | Blueprint | 0.212 | 83.338 | 28.004 |
| Development | Molt wasm2c | 0.282 | 1.761 | 1.294 |
| Shipping | C++ | 0.041 | 1.515 | 0.116 |
| Shipping | Blueprint | 0.072 | 58.540 | 17.607 |
| Shipping | Molt wasm2c | 0.126 | 1.611 | 0.967 |

[Five launches, variability, conditions and reproduction](ReferenceResults.md)

## Original run (three launches alongside a UE build)


On December 13, 2026, a call that ran 512 integer updates took 4.05 µs with the dev build and 2.53 µs with release. Reading the same Actor's position 128 times took 19.74 µs with release. These results cover one machine running a separate UE source build in the background.

## Time per function call

Median time in ns, lower is better. The ratio divides dev time by release time. Both profiles ran in Wasmtime under Development Editor. The release label refers to Rust optimization. Packaged wasm2c and Shipping performance remain untested here.

| Case | Molt dev | Molt release | dev / release |
|---|---:|---:|---:|
| BenchCall | 929.7 | 882.1 | 1.05× |
| BenchMath | 4045.3 | 2529.6 | 1.60× |
| BenchRead | 20253.2 | 19744.2 | 1.03× |

| Profile | Case | Run 1 | Run 2 | Run 3 | Median | Min – max of 45 batches |
|---|---|---:|---:|---:|---:|---:|
| dev | BenchCall | 929.7 | 773.0 | 1318.8 | 929.7 | 660.4 – 1452.9 |
| dev | BenchMath | 4045.3 | 3984.2 | 7940.6 | 4045.3 | 3955.0 – 11338.2 |
| dev | BenchRead | 20253.2 | 15441.8 | 26984.9 | 20253.2 | 15342.5 – 29995.8 |
| release | BenchCall | 882.1 | 632.3 | 1208.8 | 882.1 | 624.2 – 1356.5 |
| release | BenchMath | 2529.6 | 2128.3 | 2761.4 | 2529.6 | 2118.0 – 2974.6 |
| release | BenchRead | 19744.2 | 14713.0 | 24720.2 | 19744.2 | 14661.1 – 27087.6 |

The release median for 128 position reads ranged from 14.71 to 24.72 µs across launches. The 0.51 µs difference between the two profiles is small relative to that variation. The integer workload took less time with release in all three runs. Repeat on an idle machine before relying on small differences.

## Setup

- Intel Core i9-13900KF, 24 cores / 32 threads, 64 GB RAM, Windows 11 Home 10.0.26300, Balanced power plan. The process ran at AboveNormal priority and requested game-thread affinity mask 0x10 (logical CPU 4). No exclusive CPU reservation or locked frequency.
- Stock UE 5.8.4 CL 58902052, Win64 Development Editor, MSVC 14.44.35226, Windows SDK 10.0.22621.0. One Actor in /Engine/Maps/Entry, separate -game processes with -nullrhi, no sound or VSync.
- Molt 0.2.0, Wasmtime 51.0.0, default Cranelift, profiling off. Rust and Cargo 1.95.0, wasm32-unknown-unknown, panic abort. The dev profile uses opt-level 0 for game and 3 for molt. Release uses opt-level 3 and thin LTO.

The C++ driver resolves the UFunction once, then passes and receives one int32 through ProcessEvent on the game thread. Seeds cycle from 1 to 256. The timed loop includes preparing arguments, dispatch, and adding returned values to a checksum. It excludes startup, compilation, spawning, lookup and logging. No baseline subtraction.

| Case | Work per call | Calls per batch | Expected sum |
|---|---|---:|---:|
| BenchCall | Return seed + 1 | 100,000 | 12,942,320 |
| BenchMath | Start at seed and repeat `x = (x * 251 + 17) % 65521` 512 times | 2,000 | 65,699,240 |
| BenchRead | Add integer Z (123) to seed 128 times, reading location each time via get_actor_location → molt_call → K2_GetActorLocation | 2,000 | 31,740,008 |

Each launch checks all 256 inputs against a C++ reference, rotates the first case each round, warms up for three batches per case and records 15. All batch sums must match. Divide elapsed time from FPlatformTime::Cycles64 by call count, take the median of 15 batch means and then the median across three launches. Ratios use unrounded values.

## Reproduction

1. Create a fresh C++ project named MoltSpeedTest using UE 5.8.4. Install the Visual Studio 2022 C++ toolchain and Rust with `rustup target add wasm32-unknown-unknown`. Copy the distribution of Molt 0.2.0 into Plugins/Molt and enable Molt in the uproject.
2. The distribution targets UE 5.9. For this test only, set EngineVersion in the copied Molt.uplugin to 5.8.0, the compatibility version checked by 5.8.4. Move Plugins/Molt/Content and Plugins/Molt/Rust/sample/sample.shape outside the project and recreate the empty Content directory under the plugin. The 5.9 sample assets cannot load on 5.8. This tests only the benchmark class.
3. Copy [benchmark](../benchmark/) to the project root. Copy [SpeedProbe.cpp](../benchmark/SpeedProbe.cpp) to Source/MoltSpeedTest. Copy Plugins/Molt/Rust to Molt at the project root. Remove the sample dependency from Molt/game/Cargo.toml and replace Molt/game/src/lib.rs with [lib.rs](../benchmark/lib.rs). Keep the editor closed to preserve the supplied bindings.
4. Run in PowerShell 7 at the project root. Archive previous Saved/Logs/Speed-*.log files before repeating.

```powershell
$engine = 'C:\Program Files\Epic Games\UE_5.8\Engine'
$project = (Resolve-Path .\MoltSpeedTest.uproject).Path
$kit = (Resolve-Path .\benchmark).Path
& "$engine\Build\BatchFiles\Build.bat" MoltSpeedTestEditor Win64 Development "-Project=$project" -WaitMutex -NoHotReloadFromIDE
if ($LASTEXITCODE) { throw 'Editor build failed' }
Push-Location .\Molt
try {
    cargo build --offline --target wasm32-unknown-unknown -p game --profile release
    if ($LASTEXITCODE) { throw 'release failed' }
    cargo build --offline --target wasm32-unknown-unknown -p game --profile dev
    if ($LASTEXITCODE) { throw 'dev failed' }
    Copy-Item .\target\wasm32-unknown-unknown\debug\game.wasm .\game.wasm
    Copy-Item .\target\wasm32-unknown-unknown\release\game.wasm .\game.release.wasm
} finally { Pop-Location }
& "$kit\Run.ps1" -EngineDir $engine -MoltProject $project
& "$engine\Binaries\ThirdParty\Python3\Win64\python.exe" "$kit\summarize.py" .\measured.csv --logs .\Saved\Logs
```

[Run.ps1](../benchmark/Run.ps1) temporarily moves game.release.wasm aside for dev runs. Order is dev/release, release/dev, dev/release. The original comparison interleaved one other configuration per pair. To check the [270 supplied rows](../benchmark/molt.csv), run [summarize.py](../benchmark/summarize.py) with just the CSV path. The log parser checks success, profile, counts, duplicate rows and sums.

| File | SHA-256 |
|---|---|
| SpeedProbe.cpp | `fbd9d2c978fb66fd687dcb8ffb776eadf9d166d101ee61544ddd08d4c553d673` |
| game.wasm (dev) | `bccd566746c14637e82c0564d34d71dc875365e2a9982b035793f9606bc7f7f9` |
| game.release.wasm | `b82d3b6d537895c62973379df56a900c76f7070f07a990e88922d382f9d9d8a5` |

Build paths in debug information may change the wasm hashes on another machine.
Even with different hashes, the same work was measured when both of these match.
`summarize.py` checks both and stops on any run that does not match.

- The return value totals match the Expected sum column
- The launch log (`Saved/Logs/Speed-*.log`) shows which wasm ran: `loading the release wasm` for release, `no release wasm` for dev

[日本語](../ja/RuntimeSpeed.md)
