# Molt の実行時間を測る

## Shipping の再測定（2026-12-24）

配布版の Shipping で、UE を呼ぶ処理を測り直した。
同じ Actor の位置を 128 回読む BenchRead は、Molt が 0.967 µs から 0.606 µs になった。
同じ回の C++ は 0.114 µs で、Molt はその約 5.3 倍。
BenchCall と BenchMath は 2026-12-13 の値から変わっていない。

1 呼び出しあたりの µs。

| 実行環境 | 実装 | BenchCall | BenchMath | BenchRead |
|---|---|---:|---:|---:|
| Shipping | C++ | 0.035 | 1.513 | 0.114 |
| Shipping | Molt wasm2c | 0.113 | 1.601 | 0.606 |

UE に届く呼び方ごとの、1 回あたりの ns。
128 回くり返す関数の時間を 128 で割った。
C++ の列は、同じ中身を C++ で書いた関数の値。

| 呼び方 | Molt | C++ |
|---|---:|---:|
| 生成された UE の関数 `get_actor_location()` | 4.7 | 0.9 |
| 手書きの入口 `location()` | 4.8 | 0.9 |
| 手書きの入口 `is_valid()` | 2.4 | — |
| 専用のホスト関数（`MLT_HOST`） | 5.2〜6.6 | 0.9 |
| props を読む | 7.3 | 0.6 |
| props に書く | 7.0 | 0.7 |

測った条件は次のとおり。

- 2026-12-13 と同じ PC、UE 5.9、Win64 の Shipping の配布版
- ゲームスレッドを 1 つの論理 CPU に固定し、5 起動の中央値を取った
- 各起動は 3 バッチのウォームアップの後に 15 バッチを記録し、その中央値を起動の値とした
- 電源プランで CPU の上限を下げて測った
- Editor と Development は測り直していない

下の 2026-12-13 の表の Shipping の Molt は、この再測定の前の版の値。
この節の起動ごとの記録と、`location()` 以降の行を測る関数は、同梱の benchmark に入っていない。

## 追加測定（2026-12-13）

1 呼び出しあたりの µs。
小さいほど短い。
Editor は Development Editor の `-game`、Development と Shipping は配布版。
BenchMath は 512 回、BenchRead は 128 回をまとめた値。
Development と Shipping の Molt は UE の関数を直接呼び出す版の値。
Editor の Molt は直接呼び出しの前の版の値で、直接呼び出し版では測っていない。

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

[5 起動の内訳、ばらつき、比較条件、再現手順](ReferenceResults.md)

## 初回の記録（別の UE ビルドと並行、3 起動）


UE 5.8.4 で Actor の関数を呼び、戻り値を得るまでの時間を測った。
512 回の整数演算を含む処理では、開発用の 4.05 µs が最適化後に 2.53 µs になった。
位置を 128 回読む処理では、最適化後も 19.74 µs かかった。

## 1 回の関数呼び出しにかかった時間

単位は ns。
小さいほど短い。
右端は dev の所要時間を release で割った値。

| ケース | Molt dev | Molt release | dev / release |
|---|---:|---:|---:|
| BenchCall | 929.7 | 882.1 | 1.05× |
| BenchMath | 4045.3 | 2529.6 | 1.60× |
| BenchRead | 20253.2 | 19744.2 | 1.03× |

release は Rust のビルド設定を指す。
両方とも Development Editor 上で Wasmtime を使った。
パッケージ版の wasm2c や Shipping の性能はこの表から推定できない。

BenchRead では `get_actor_location()` が `molt_call` 経由で UE の `K2_GetActorLocation` を呼ぶ。
19.74 µs はループと戻り値の処理を含めた 128 回分の時間。
専用ホスト関数のコストは測っていない。

## 起動ごとの結果（ns / 呼び出し）

| 構成 | ケース | 起動 1 | 起動 2 | 起動 3 | 代表値 | 全45バッチの最小 – 最大 |
|---|---|---:|---:|---:|---:|---:|
| dev | BenchCall | 929.7 | 773.0 | 1318.8 | 929.7 | 660.4 – 1452.9 |
| dev | BenchMath | 4045.3 | 3984.2 | 7940.6 | 4045.3 | 3955.0 – 11338.2 |
| dev | BenchRead | 20253.2 | 15441.8 | 26984.9 | 20253.2 | 15342.5 – 29995.8 |
| release | BenchCall | 882.1 | 632.3 | 1208.8 | 882.1 | 624.2 – 1356.5 |
| release | BenchMath | 2529.6 | 2128.3 | 2761.4 | 2529.6 | 2118.0 – 2974.6 |
| release | BenchRead | 19744.2 | 14713.0 | 24720.2 | 19744.2 | 14661.1 – 27087.6 |

例えば BenchRead の release は起動ごとに 14.71〜24.72 µs と幅がある。
dev と release の代表値の差は約 0.51 µs で、この環境では最適化の効果を切り分けにくい。
整数演算では 3 回とも release の方が短かった。

## 環境と測り方

| 項目 | 条件 |
|---|---|
| 実測日 | 2026-12-13（日本時間） |
| PC | Core i9-13900KF、24 コア / 32 スレッド、RAM 64 GB、Windows 11 Home 10.0.26300、電源はバランス |
| UE | 通常版 5.8.4（CL 58902052）、Win64 Development Editor、MSVC 14.44.35226、Windows SDK 10.0.22621.0 |
| 起動 | UnrealEditor.exe、`/Engine/Maps/Entry -game -nullrhi -NoSound -Unattended -NoSplash -NoVSync -NoLiveCoding -SpeedTest`。描画なし、独立プロセス、1 Actor |
| CPU | プロセス優先度 AboveNormal、ゲームスレッドにマスク `0x10`（論理 CPU 4）を指定。占有や実効クロックの固定はしていない |
| Molt | 0.2.0、Wasmtime 51.0.0、既定の Cranelift、プロファイル計測なし、wasm32-unknown-unknown |
| Rust | rustc / Cargo 1.95.0。dev は game が opt-level 0、molt が 3。release は opt-level 3、Thin LTO。どちらも panic=abort |
| 並行負荷 | 別の UE ソースビルドが進行中。CPU とメモリ帯域の競合は変動する。負荷のない環境での絶対値や小差の優劣は判断できない |

C++ で UFunction を先に検索し、ゲームスレッドから `ProcessEvent` で int32 を 1 個渡して int32 を受け取った。
入力は 1〜256 の繰り返し。
Actor の生成、関数検索、起動、コンパイル、ログ出力を除き、引数の準備と戻り値の加算を含むループを `FPlatformTime::Cycles64` で測った。
空ループ分の差し引きはない。

| ケース | 1 呼び出しの中身 | 1 バッチの呼び出し数 | 戻り値の合計 |
|---|---|---:|---:|
| BenchCall | 入力に 1 を足して返す | 100,000 | 12,942,320 |
| BenchMath | 入力を初期値に `x = (x * 251 + 17) % 65521` を 512 回 | 2,000 | 65,699,240 |
| BenchRead | 同じ Actor の位置を 128 回読み、Z（123）を整数に変換して入力に加算 | 2,000 | 31,740,008 |

各起動で 256 入力すべてを C++ の参照値と照合した。
3 ケースの先頭を毎回ずらし、各 3 バッチをウォームアップに使ってから各 15 バッチを記録した。
全バッチの合計値を照合し、失敗時にはその起動の結果を採用しない。
1 バッチの経過時間を呼び出し数で割り、各起動の 15 個の中央値を求めた。
代表値は 3 起動の中央値。
表では小数第 1 位まで示し、比率は丸める前の値で計算した。

## 追試の手順

別の作業を保存し、空の C++ プロジェクト `MoltSpeedTest` を用意する。
既存のゲームのコードを上書きしないよう、以下は新規プロジェクトで行う。

1. UE 5.8.4、Visual Studio 2022 の C++ ツール、Rust と `rustup target add wasm32-unknown-unknown` を用意する。
   配布版 Molt 0.2.0 を `Plugins/Molt` にコピーし、uproject の Plugins に `{"Name":"Molt","Enabled":true}` を入れる。
2. 0.2.0 は UE 5.9 用。
   今回の 5.8.4 では、コピーした `Molt.uplugin` の `EngineVersion` を互換判定に使う `5.8.0` にする。
   5.9 で保存された `Plugins/Molt/Content` と `Plugins/Molt/Rust/sample/sample.shape` をプロジェクト外へ退避し、空の `Plugins/Molt/Content` を作る。
   この手順で確認したのは計測クラスの動作まで。
3. [benchmark](../benchmark/) をプロジェクト直下へコピーする。
   [SpeedProbe.cpp](../benchmark/SpeedProbe.cpp) を `Source/MoltSpeedTest/` へ置く。
   `Plugins/Molt/Rust` をフォルダーごと `Molt` としてプロジェクト直下へコピーし、`Molt/game/Cargo.toml` の `sample = ...` の行を削除する。
   [lib.rs](../benchmark/lib.rs) を `Molt/game/src/lib.rs` に置く。
   自動生成された別のバインディングに置き換わらないよう、計測前に GUI で開かない。
4. エディターを閉じ、プロジェクト直下から PowerShell 7 で次を実行する。
   空き CPU の多い状態でも追試し、別マシンの値は分けて扱う。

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

[Run.ps1](../benchmark/Run.ps1) は開発用の測定中に限り `game.release.wasm` を一時退避し、終了後に戻す。
実行順は dev・release、release・dev、dev・release。
元の計測では別の比較対象を各組に 1 回ずつ挟んだ。
再実行時は `Saved/Logs/Speed-*.log` を先に退避する。

[summarize.py](../benchmark/summarize.py) は各ログの成功印、wasm の選択、行数、重複、合計値を検査する。
収録済みの結果だけを再集計するには、上の最後のコマンドで `measured.csv` 以降を `"$kit\molt.csv"` に置き換える。

## 測定に使ったファイル

[全270件のCSV](../benchmark/molt.csv) · [English](../en/RuntimeSpeed.md)

| File | SHA-256 |
|---|---|
| SpeedProbe.cpp | `fbd9d2c978fb66fd687dcb8ffb776eadf9d166d101ee61544ddd08d4c553d673` |
| game.wasm (dev) | `bccd566746c14637e82c0564d34d71dc875365e2a9982b035793f9606bc7f7f9` |
| game.release.wasm | `b82d3b6d537895c62973379df56a900c76f7070f07a990e88922d382f9d9d8a5` |

デバッグ情報にビルドパスが入るため、別の環境で作った wasm はハッシュが変わり得る。
ハッシュが違っても、次の 2 つが合えば同じ処理を測れている。
`summarize.py` もこの 2 つを照合し、合わない起動があれば止まる。

- 戻り値の合計が、測る内容の表の値と一致する
- 起動ログ（`Saved/Logs/Speed-*.log`）に、測った wasm の種類を示す行がある。
  release は `loading the release wasm`、dev は `no release wasm`
