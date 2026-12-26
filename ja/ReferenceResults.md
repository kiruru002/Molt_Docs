# C++・Blueprint・Molt の実行時間

Shipping で整数演算を 512 回行う関数は C++ が 1.515 µs、Molt が 1.611 µs、Blueprint が 58.540 µs だった。
入力に 1 を足して返すだけの関数では、Blueprint の方が Molt より短かった。

3 方式で計 50 起動、2,250 バッチを測定した。
各数字は 5 起動の中央値。
Development と Shipping の Molt は、UE の関数を直接呼び出す版で測り直した値。
Editor の Molt は直接呼び出しの前の版で測った値で、直接呼び出し版では測っていない。

Shipping の Molt は 2026-12-24 に測り直し、BenchRead が 0.606 µs になった。
下の表と CSV は 2026-12-13 の値のまま。
新しい値は [Molt の実行時間を測る](RuntimeSpeed.md) の先頭の節。

## 1 呼び出しあたりの時間（µs）

小さいほど短い。
Editor は Development Editor を `-game` で実行。
Development と Shipping は Win64 のパッケージ版。
Molt の dev / release は Rust の設定を表す。

| 実行環境 | 実装 | BenchCall | BenchMath | BenchRead |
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

CSV の `W2C` の行は直接呼び出しの前の Molt の値。

## 表の行と設定

| 表の行 | 当たる場面 | 設定 |
|---|---|---|
| Editor の C++・Blueprint | エディタで遊ぶ | 普段のエディタ(Development Editor でビルドした物)。測ったのは `UnrealEditor.exe <uproject> -game`(エディタの Standalone Game と同じ起動) |
| Editor の Molt dev | エディタで遊ぶ。PIE はいつもこれ | wasmtime で、cargo の dev ビルド(`Molt/game.wasm`)を動かす。PIE は出荷用の wasm があっても dev を読む |
| Editor の Molt release | エディタの `-game`・Standalone Game で、出荷用の wasm があるとき | `molt.BuildRelease` で `Molt/game.release.wasm` を作る。ログに `loading the release wasm` が出る |
| Development | 社内で遊ぶパッケージ | Project Settings > Project > Packaging > Build Configuration を Development。RunUAT は `BuildCookRun -clientconfig=Development`。Molt は出荷用の wasm を wasm2c で C にして EXE に入れる |
| Shipping | 配るパッケージ | 同じ所を Shipping。RunUAT は `BuildCookRun -clientconfig=Shipping`。Molt は Development と同じ |

- PIE の C++・Blueprint は測っていない。PIE はエディタのプロセスの中で動くので、Editor の行に近い(推測)
- DebugGame・Test は測っていない
- Molt の wasm2c は、プロジェクトに Rust のワークスペース(`Molt/Cargo.toml`)があるときのパッケージの形。Development と Shipping の差は UE の実行ファイルの構成の差で、Molt 側に切り替える設定は無い

## Development の時間 ÷ Shipping の時間

1 を超えると Shipping の方が短い。
各構成の丸め前の代表値で計算した。

| 実装 | BenchCall | BenchMath | BenchRead |
|---|---:|---:|---:|
| C++ | 4.04× | 1.08× | 2.10× |
| Blueprint | 2.94× | 1.42× | 1.59× |
| Molt wasm2c | 2.25× | 1.09× | 1.34× |

### 処理の種類で差が変わる

- 短い関数の往復は Shipping で C++ が 0.041 µs、Blueprint が 0.072 µs、Molt が 0.126 µs。
  呼び出すたびに発生する処理が効く。
- 整数演算は Shipping で Molt が C++ より約 6.3% 長かった。
  起動ごとの中央値は C++ が 1.511〜1.532 µs、Molt が 1.605〜1.614 µs。
  今回の 5 起動では範囲が重ならなかった。
- 同じ Actor の位置を 128 回読むと、Shipping の Molt は C++ の約 8.3 倍の時間を要した。
  2026-12-24 の再測定では 0.606 µs で、同じ回の C++ の約 5.3 倍（[Molt の実行時間を測る](RuntimeSpeed.md)）。
  Blueprint に対しては約 5.5% だった。
  座標に変化がない処理なら、ループ外で一度だけ取得できるかが検討点になる。
- Editor の最初の 2 巡では、複数の実装で後半より長い時間が出た。
  全起動を集計した。
  Editor と配布版では実行系も変わるため、差を Rust の最適化設定だけに帰することはできない。

## 初回から再測定でどう変わったか

初回 → 今回（µs）。
初回は別の UE ビルドが進行中で各 3 起動。
今回はその終了後に各 5 起動し、累積ループ対策で計測区間も分割した。
差の原因をバックグラウンド負荷だけに限定できない。

| 実装 | BenchCall | BenchMath | BenchRead |
|---|---:|---:|---:|
| Molt dev | 0.930 → 0.675 | 4.045 → 3.982 | 20.253 → 15.886 |
| Molt release | 0.882 → 0.617 | 2.530 → 2.117 | 19.744 → 14.797 |

## 起動別の中央値（µs）

### Editor

| 実装 | 関数 | 1 | 2 | 3 | 4 | 5 | MAD % |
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

| 実装 | 関数 | 1 | 2 | 3 | 4 | 5 | MAD % |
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

| 実装 | 関数 | 1 | 2 | 3 | 4 | 5 | MAD % |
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

Development と Shipping の Molt の 1〜5 は、直接呼び出し版だけを続けて起動した回の順番。
C++・Blueprint の巡とは対応しない。

## どこからどこまで測ったか

時間は **UE の C++ から Actor の関数を 1 回呼んで値を受け取るまで**。
全方式で UFunction を先に検索し、同じ `ProcessEvent` で int32 を渡して int32 を受け取る。
C++ もリフレクションを通る。
通常の C++ 直接呼び出しや、フレーム全体の速さは比較していない。

| 関数 | 1 回の中身 | 呼び出し数 / バッチ | 戻り値の合計 |
|---|---|---:|---:|
| BenchCall | 入力に 1 を足して返す | 100,000 | 12,942,320 |
| BenchMath | 入力を初期値に `x = (x * 251 + 17) % 65521` を 512 回 | 2,000 | 65,699,240 |
| BenchRead | 位置を 128 回取得し、Z（123）を整数に変換して入力に加算 | 2,000 | 31,740,008 |

C++ は UFUNCTION。
座標取得にはインライン展開を抑えた関数を使い、Editor 版のオブジェクトファイルで呼び出しが 128 回のループ内に残ることを確認した。
Blueprint は C++ がシグネチャだけを宣言し、子 BP が標準ノードで加算、乗算、剰余、ForLoop、位置取得、ベクトル分解、整数変換を行う。
各起動で三つの UFunction が非ネイティブでバイトコードを持つことを検査した。
Editor の Molt は `get_actor_location → molt_call → K2_GetActorLocation` を使用。
Development と Shipping の Molt は、wasm2c が作った型つきの C++ の受け口から `K2_GetActorLocation` を直接呼ぶ。
`molt_call` の表引きとリフレクションは通らない。
BenchRead は 128 回分のループと戻り値処理を含む。

### 条件とばらつき

- 2026-12-13、日本時間。
  Windows 11 Home 10.0.26300、Core i9-13900KF（24 コア / 32 スレッド）、64 GB、電源はバランス。
  UE 5.8.4 通常版 CL 58902052、Win64、MSVC 14.44.35226、Windows SDK 10.0.22621.0。
- `/Engine/Maps/Entry`、1 Actor、`-nullrhi -NoSound -Unattended -NoSplash -NoVSync`。
  プロセスは AboveNormal、ゲームスレッドに論理 CPU 4（0x10）を指定。
  専有やクロック固定はしていない。
  別の UE ビルドが終了した後に測定を開始した。
  別の UE エディターも起動していたため、完全な無負荷は保証できない。
- Editor は Development Editor の `-game`。
  Molt 0.2.0 は Wasmtime 51.0.0 の既定設定。
  Rust 1.95.0、wasm32-unknown-unknown、game の dev は opt-level 0、release は 3 と Thin LTO。
  molt クレートは両方 3。
  配布版はどちらも release wasm を wabt 1.0.38 の wasm2c で変換して組み込んだ。
  Editor の release と変換入力の SHA-256 は一致した。
- Development と Shipping の Molt は同じ日に、直接呼び出しを入れた版を同じ測定コードと起動条件で各 5 起動測った。
  C++・Blueprint とは別の回の測定。
  組み込んだ wasm は Editor の行で測った wasm とは異なる。
- 起動ごとに 1〜256 の全入力を照合し、各バッチの合計も照合した。
  3 ケースを順送りし、各 3 バッチをウォームアップ、15 バッチを記録した。
  BenchMath と BenchRead は 125 呼び出しずつ 16 分割し、各区間の前に `GInitRunaway()` で BP の累積ループカウンターを初期化した。
  上限設定は変更していない。
  上限に達した予備試行は除外した。
- `FPlatformTime::Cycles64` で区間を計り、合算して呼び出し数で割った。
  引数準備と戻り値の加算を含む。
  起動、生成、検索、カウンター初期化、ファイル出力は範囲外。
  基準値の差し引きはない。
- 起動ごとの 15 個のバッチ平均の中央値を取り、5 起動の中央値を代表値とした。
  MAD % は 5 起動の値と代表値との差の絶対値の中央値を、代表値で割って 100 倍した値。
  外れた起動を消さず、全 5 回を併記した。
  5 回では統計的な優劣まで判定できない。

## 再現手順

1. [前回の準備手順](RuntimeSpeed.md#追試の手順)を使い、新規の MoltSpeedTest に UE 5.8.4、Molt 0.2.0、[測定コード一式](../benchmark/) を用意する。
   5.9 用サンプルを退避し、game.wasm と game.release.wasm を作ったところで止める。
   旧 Run.ps1 と旧集計は実行しない。
2. ゲーム既定マップを `/Engine/Maps/Entry` にする。
   Shipping ではコマンドラインでのマップ上書きが無効なため、DefaultEngine.ini の `[/Script/EngineSettings.GameMapsSettings]` に `GameDefaultMap=/Engine/Maps/Entry` を指定する。
   既存の同名キーがあれば置換する。
3. エディターを閉じ、新規プロジェクト直下から PowerShell 7 で次を実行する。
   計測用のモジュール設定をコピーし、[グラフ生成コード](../benchmark/references/BuildSpeedGraph.cpp) が BP_SpeedProbe を作る。
   既存の同名アセットには上書きしない。
   初回のコンパイルと生成が終わったら、他のビルドを止めてから測る。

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

4. 配布版の測定には、以下のスクリプトで [配布版ドライバー](../benchmark/references/PackagedSpeedProbe.cpp.txt) を使う。
   Editor 版と同じループを使い、起動時に `-SpeedTest -ProbeClass=…` がそろった場合だけ実行する。
   Shipping のログ設定を変えず、タイマー停止後に `Saved/Reference-<PID>.txt` を書き出す。
   構成名、クラス、Entry、終了状態、45 行を照合してから保存する。
5. 既存の DefaultGame.ini があれば `[/Script/UnrealEd.ProjectPackagingSettings]` に `+DirectoriesToAlwaysCook=(Path="/Game")` を加える。
   専用の小さなプロジェクトで BP を確実に Cook するための設定。
   初回は構成間で変換ツールの出力が競合しないよう、MakeW2C.py を 1 回先行実行する。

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

[Editor 計測](../benchmark/references/RunReferences.ps1) と [配布版計測](../benchmark/references/MeasurePackages.ps1) は 1 ケース群につきプロセスを 1 回起動する。
実装の順番を変え、配布版は同じ実装で先に起動する構成を入れ替える。
元の比較では、公開表に含めていない別の実装も各巡に 1 回入れた。
既存の `Saved/Logs/Reference-*.log` と `Saved/Measured` は再測定の前に退避する。
公開している CSV は [集計スクリプト](../benchmark/references/summarize_references.py) にパスだけ渡して再集計できる。
各 CSV の 1 行は 1 バッチの 1 呼び出しあたりの ns。
`W2C` は Molt の wasm2c 版。

