# C++, Blueprint and Molt runtime measurements

In Shipping, a function performing 512 integer updates took 1.515 µs in C++, 1.611 µs in Molt and 58.540 µs in Blueprint. Blueprint took less time than Molt for a function that just returned the input plus one.

These results cover 50 launches and 2,250 measured batches. Each summary value is the median of five launches. Development and Shipping Molt values were remeasured with the version that calls UE functions directly. Editor Molt values come from the version before direct calls; the direct-call version was not measured in Editor.

Shipping Molt was remeasured on 2026-12-24, and BenchRead came to 0.606 µs. The table and CSV files below still hold the 2026-12-13 values. The new values are in the first section of [Molt runtime measurements](RuntimeSpeed.md).

## Time per call (µs)

Lower is faster. Editor means Development Editor with `-game`. Development and Shipping use packaged Win64 executables. Molt dev and release refer to Rust profiles.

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

[Editor CSV](../benchmark/references/Editor.csv) · [Development CSV](../benchmark/references/Development.csv) · [Shipping CSV](../benchmark/references/Shipping.csv)

The `W2C` rows in the CSV files hold Molt values from before direct calls.

## Which settings each row means

| Row | When it applies | Settings |
|---|---|---|
| Editor C++ and Blueprint | Playing in the editor | The usual editor (built as Development Editor). Measured with `UnrealEditor.exe <uproject> -game`, the same launch as Standalone Game in the editor |
| Editor Molt dev | Playing in the editor. PIE always uses this | Wasmtime runs the cargo dev build (`Molt/game.wasm`). PIE reads the dev build even when a release wasm exists |
| Editor Molt release | `-game` or Standalone Game in the editor, when a release wasm exists | `molt.BuildRelease` writes `Molt/game.release.wasm`. The log shows `loading the release wasm` |
| Development | Packages for internal play | Project Settings > Project > Packaging > Build Configuration set to Development. With RunUAT, `BuildCookRun -clientconfig=Development`. Molt turns the release wasm into C with wasm2c and builds it into the EXE |
| Shipping | Packages you ship | The same setting set to Shipping. With RunUAT, `BuildCookRun -clientconfig=Shipping`. Molt works as in Development |

- C++ and Blueprint in PIE were not measured. PIE runs inside the editor process, so it should be close to the Editor rows (an estimate)
- DebugGame and Test were not measured
- wasm2c is how Molt packages a project that has a Rust workspace (`Molt/Cargo.toml`). Development and Shipping differ only in the UE executable configuration; Molt has no setting to switch

## Development time divided by Shipping time

A ratio above 1 means Shipping took less time. Ratios use unrounded medians.

| Implementation | BenchCall | BenchMath | BenchRead |
|---|---:|---:|---:|
| C++ | 4.04× | 1.08× | 2.10× |
| Blueprint | 2.94× | 1.42× | 1.59× |
| Molt wasm2c | 2.25× | 1.09× | 1.34× |

### The workload matters

- The Shipping round trip took 0.041 µs in C++, 0.072 µs in Blueprint and 0.126 µs in Molt. Dispatch costs matter for small functions.
- Shipping integer work took about 6.3% longer in Molt than in C++. The five launch medians ranged from 1.511 to 1.532 µs in C++ and 1.605 to 1.614 µs in Molt. These ranges did not overlap.
- For 128 position reads in Shipping, Molt took about 8.3 times the C++ time and 5.5% of the Blueprint time. Remeasured on 2026-12-24, Molt took 0.606 µs, about 5.3 times the C++ time of the same run ([Molt runtime measurements](RuntimeSpeed.md)). Where position is constant, consider reading it once before the loop.
- Several Editor cases took longer on the first two passes. All launches were retained. The runtime also changes between Editor and packaged builds, so the difference cannot be attributed solely to the Rust optimization level.

## Earlier and repeated Editor measurements

Earlier → current (µs). The earlier three-launch test ran alongside a UE build. This repeat used five launches after the build finished and split the two loop cases into blocks. Background load alone cannot explain all changes.

| Implementation | BenchCall | BenchMath | BenchRead |
|---|---:|---:|---:|
| Molt dev | 0.930 → 0.675 | 4.045 → 3.982 | 20.253 → 15.886 |
| Molt release | 0.882 → 0.617 | 2.530 → 2.117 | 19.744 → 14.797 |

## Medians per launch (µs)

### Editor

| Implementation | Function | 1 | 2 | 3 | 4 | 5 | MAD % |
|---|---|---:|---:|---:|---:|---:|---:|
| C++ | BenchCall | 0.544 | 0.580 | 0.409 | 0.404 | 0.403 | 1.4 |
| C++ | BenchMath | 2.057 | 2.412 | 1.899 | 1.903 | 1.888 | 0.8 |
| C++ | BenchRead | 0.940 | 1.129 | 0.617 | 0.610 | 0.608 | 1.5 |
| Blueprint | BenchCall | 0.646 | 0.823 | 0.483 | 0.502 | 0.490 | 3.8 |
| Blueprint | BenchMath | 210.058 | 218.055 | 156.983 | 157.261 | 160.756 | 2.3 |
| Blueprint | BenchRead | 63.591 | 69.494 | 51.373 | 51.573 | 51.783 | 0.8 |
| Molt dev | BenchCall | 0.813 | 1.163 | 0.675 | 0.664 | 0.660 | 2.2 |
| Molt dev | BenchMath | 3.982 | 6.223 | 3.983 | 3.960 | 3.965 | 0.4 |
| Molt dev | BenchRead | 16.920 | 22.328 | 15.677 | 15.886 | 15.571 | 2.0 |
| Molt release | BenchCall | 0.980 | 1.215 | 0.617 | 0.616 | 0.611 | 0.9 |
| Molt release | BenchMath | 2.802 | 2.802 | 2.108 | 2.117 | 2.105 | 0.6 |
| Molt release | BenchRead | 19.400 | 19.278 | 14.710 | 14.797 | 14.474 | 2.2 |

### Development

| Implementation | Function | 1 | 2 | 3 | 4 | 5 | MAD % |
|---|---|---:|---:|---:|---:|---:|---:|
| C++ | BenchCall | 0.165 | 0.167 | 0.166 | 0.165 | 0.165 | 0.0 |
| C++ | BenchMath | 1.641 | 1.642 | 1.640 | 1.642 | 1.641 | 0.0 |
| C++ | BenchRead | 0.241 | 0.241 | 0.244 | 0.244 | 0.243 | 0.4 |
| Blueprint | BenchCall | 0.212 | 0.210 | 0.212 | 0.213 | 0.213 | 0.3 |
| Blueprint | BenchMath | 83.358 | 82.936 | 83.069 | 83.489 | 83.338 | 0.2 |
| Blueprint | BenchRead | 28.004 | 27.908 | 27.965 | 28.059 | 28.055 | 0.2 |
| Molt wasm2c | BenchCall | 0.284 | 0.280 | 0.282 | 0.279 | 0.283 | 0.6 |
| Molt wasm2c | BenchMath | 1.765 | 1.761 | 1.761 | 1.761 | 1.763 | 0.0 |
| Molt wasm2c | BenchRead | 1.294 | 1.289 | 1.294 | 1.292 | 1.294 | 0.0 |

### Shipping

| Implementation | Function | 1 | 2 | 3 | 4 | 5 | MAD % |
|---|---|---:|---:|---:|---:|---:|---:|
| C++ | BenchCall | 0.040 | 0.045 | 0.045 | 0.041 | 0.041 | 2.2 |
| C++ | BenchMath | 1.511 | 1.531 | 1.532 | 1.515 | 1.514 | 0.2 |
| C++ | BenchRead | 0.117 | 0.116 | 0.118 | 0.114 | 0.114 | 1.4 |
| Blueprint | BenchCall | 0.073 | 0.069 | 0.069 | 0.073 | 0.072 | 0.7 |
| Blueprint | BenchMath | 58.625 | 56.848 | 57.171 | 58.569 | 58.540 | 0.1 |
| Blueprint | BenchRead | 17.607 | 17.261 | 17.238 | 17.615 | 17.612 | 0.0 |
| Molt wasm2c | BenchCall | 0.126 | 0.126 | 0.125 | 0.126 | 0.124 | 0.5 |
| Molt wasm2c | BenchMath | 1.614 | 1.612 | 1.608 | 1.611 | 1.605 | 0.1 |
| Molt wasm2c | BenchRead | 0.967 | 0.967 | 0.963 | 0.969 | 0.965 | 0.2 |

For Molt in Development and Shipping, columns 1 to 5 are consecutive launches of the direct-call version only. They do not line up with the C++ and Blueprint passes.

## What one call includes

A C++ driver looks up a UFunction once and invokes it on one Actor via ProcessEvent with one int32 argument and one int32 result. Even C++ pays reflected dispatch. The comparison covers these calls only, excluding direct native calls, frame time, startup and compilation.

| Case | Work per call | Calls per batch | Sum |
|---|---|---:|---:|
| BenchCall | Return seed + 1 | 100,000 | 12,942,320 |
| BenchMath | Repeat `x = (x * 251 + 17) % 65521` 512 times, starting at seed | 2,000 | 65,699,240 |
| BenchRead | Add integer Z (123) to seed 128 times, reading position each time | 2,000 | 31,740,008 |

The native UFUNCTION uses a noinline helper for each position read. Editor object code retained a call inside a 128-iteration loop. The child Blueprint implements the signatures with standard arithmetic, ForLoop, Get Actor Location, Break Vector and truncation nodes. The driver checks that each BP function is non-native with nonempty bytecode. Editor Molt reads via get_actor_location → molt_call → K2_GetActorLocation. Development and Shipping Molt call K2_GetActorLocation directly from a typed C++ entry point generated by wasm2c, skipping the molt_call table lookup and reflection. BenchRead covers all 128 reads and the loop.

### Setup and variability

- December 13, 2026 JST. Windows 11 Home 10.0.26300, Core i9-13900KF (24 cores, 32 threads), 64 GB, Balanced power plan. Stock UE 5.8.4 CL 58902052, Win64, MSVC 14.44.35226, Windows SDK 10.0.22621.0.
- /Engine/Maps/Entry, one Actor, `-nullrhi -NoSound -Unattended -NoSplash -NoVSync`, AboveNormal process priority, game-thread mask 0x10 (logical CPU 4). No exclusive core or locked frequency. Measurement began after a separate UE build finished. Another editor was open, so background load could vary.
- Editor means Development Editor with -game. Molt 0.2.0 uses Wasmtime 51.0.0 defaults, Rust 1.95.0, wasm32-unknown-unknown. Game code uses opt-level 0 for dev and 3 with thin LTO for release. The molt crate uses 3 in both. Both packaged builds embed the same release wasm converted by wabt 1.0.38 wasm2c. Its input matched the Editor release wasm by SHA-256.
- Development and Shipping Molt were measured on the same day with the direct-call version, using the same driver and launch settings, five launches each. This was a separate run from C++ and Blueprint, and the embedded wasm differs from the one measured in the Editor rows.
- Each launch checks 256 seeds against C++ and validates every batch sum. Rotate case order, warm up for three batches per case and record 15. BenchMath and BenchRead use 16 blocks of 125 calls with GInitRunaway() before timing each block to clear accumulated BP iterations. The normal limit remains in place. A pilot that hit this limit was discarded.
- Sum FPlatformTime::Cycles64 intervals and divide by call count. Argument setup and checksum accumulation are timed. Lookup, spawning, counter resets and reporting are excluded. No baseline subtraction.
- Each launch reports the median of 15 batch means. The table reports the median of five launches. MAD % is 100 times the median absolute deviation across launch medians divided by their median. All five launches are shown. Five observations do not establish statistical significance.

## Reproduction

1. Follow the [earlier setup](RuntimeSpeed.md#reproduction) in a fresh MoltSpeedTest project with stock UE 5.8.4, Molt 0.2.0 and the complete [benchmark directory](../benchmark/). Move the 5.9 samples aside and stop after creating game.wasm and game.release.wasm. Skip the earlier Run.ps1 and parser.
2. Set GameDefaultMap=/Engine/Maps/Entry in the [/Script/EngineSettings.GameMapsSettings] section of Config/DefaultEngine.ini. Replace any previous value. Shipping ignores the map override on the command line.
3. Close the editor. From the fresh project root run the commands below in PowerShell 7. These copy the module settings and [generate the Blueprint](../benchmark/references/BuildSpeedGraph.cpp) without overwriting an existing asset. Allow other builds to finish before measuring.

```powershell
$engine = 'C:\Program Files\Epic Games\UE_5.8\Engine'
$project = (Resolve-Path .\MoltSpeedTest.uproject).Path
$refs = (Resolve-Path .\benchmark\references).Path
$source = '.\Source\MoltSpeedTest'
Copy-Item "$refs\*.cpp","$refs\*.h","$refs\MoltSpeedTest.Build.cs" $source
& "$engine\Build\BatchFiles\Build.bat" MoltSpeedTestEditor Win64 Development "-Project=$project" -WaitMutex -NoHotReloadFromIDE
if ($LASTEXITCODE) { throw 'Build failed' }
$log = Join-Path $PWD 'Saved\Logs\CreateSpeed.log'
if (!(Test-Path .\Content\BP_SpeedProbe.uasset)) {
    $argsUE = @(('"' + $project + '"'), '-nullrhi', '-unattended', '-NoSound', '-NoSplash', '-NoLiveCoding', '-MakeSpeedBlueprint', '-ExecCmds=Bench.MakeSpeedBlueprint', ('-abslog="' + $log + '"'))
    $editor = Start-Process "$engine\Binaries\Win64\UnrealEditor.exe" -WindowStyle Hidden -ArgumentList $argsUE -PassThru
    if (!$editor.WaitForExit(180000) -or $editor.ExitCode -or !(Select-String -Path $log -Pattern 'Graph build saved=1' -Quiet)) { throw 'BP generation failed' }
}
& "$refs\RunReferences.ps1" -EngineDir $engine -MoltProject $project
& "$engine\Binaries\ThirdParty\Python3\Win64\python.exe" "$refs\summarize_references.py" .\rerun.csv --logs .\Saved\Logs
```

4. Switch to the [packaged driver](../benchmark/references/PackagedSpeedProbe.cpp.txt) below. The timed loop is identical. It requires both -SpeedTest and -ProbeClass. It writes Saved/Reference-<PID>.txt after timing with standard Shipping logging unchanged. The runner checks build, class, Entry, completion and 45 rows.
5. If DefaultGame.ini already exists, add `+DirectoriesToAlwaysCook=(Path="/Game")` under `[/Script/UnrealEd.ProjectPackagingSettings]` for this tiny test project to include the BP. Run MakeW2C.py once before the dual build to avoid two initial builds writing the same converter files.

```powershell
$py = "$engine\Binaries\ThirdParty\Python3\Win64\python.exe"
Copy-Item "$refs\PackagedSpeedProbe.cpp.txt" "$source\SpeedProbe.cpp"
if (!(Test-Path .\Config\DefaultGame.ini)) {
    @('[/Script/UnrealEd.ProjectPackagingSettings]', '+DirectoriesToAlwaysCook=(Path="/Game")') | Set-Content .\Config\DefaultGame.ini
}
& $py .\Plugins\Molt\Tools\MakeW2C.py --prebuild "$PWD" Game
if ($LASTEXITCODE) { throw 'wasm2c failed' }
& "$engine\Build\BatchFiles\RunUAT.bat" BuildCookRun "-project=$project" -noP4 -platform=Win64 -clientconfig=Development+Shipping -build -cook -stage -pak -package -skipbuildeditor -nocompileeditor -nocompile -utf8output -unattended -nullrhi -map=/Engine/Maps/Entry
if ($LASTEXITCODE) { throw 'Packaging failed' }
& "$refs\MeasurePackages.ps1" -MoltRoot "$PWD"
foreach ($build in 'Development','Shipping') {
    & $py "$refs\summarize_references.py" "$build.csv" --logs ".\Saved\Measured\$build" --build $build
}
```

[Editor](../benchmark/references/RunReferences.ps1) and [packaged](../benchmark/references/MeasurePackages.ps1) runners start fresh processes, rotate implementation order and vary which packaged build goes first. The original comparison interleaved one additional implementation per pass, omitted from the public table. Archive Saved/Logs/Reference-*.log and Saved/Measured before repeating. To re-analyse a supplied CSV pass only its path to [the parser](../benchmark/references/summarize_references.py). Each row is one batch mean in ns per call. W2C denotes Molt via wasm2c.

