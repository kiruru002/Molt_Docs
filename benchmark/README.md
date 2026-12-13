# Benchmark / 計測コード

Code and raw data for [Runtime speed](../en/RuntimeSpeed.md) and [Reference results](../en/ReferenceResults.md).
[実行時間の計測](../ja/RuntimeSpeed.md)・[比較の結果](../ja/ReferenceResults.md)で使ったコードと生データ。

To copy the whole folder, open it on GitHub: [kiruru002/Molt_Docs/benchmark](https://github.com/kiruru002/Molt_Docs/tree/main/benchmark)
フォルダーごと写すときは GitHub から取る

## Molt only / Molt だけ

| File | |
|---|---|
| [Run.ps1](Run.ps1) | Runs the editor measurement / エディタで測る |
| [SpeedProbe.cpp](SpeedProbe.cpp) | C++ caller / C++ の呼び出し元 |
| [lib.rs](lib.rs) | Rust class measured / 測る Rust のクラス |
| [summarize.py](summarize.py) | Checks the logs and writes the CSV / ログを照合して CSV にする |
| [molt.csv](molt.csv) | Raw data / 生データ |

## C++, Blueprint and Molt / C++・Blueprint・Molt

| File | |
|---|---|
| [RunReferences.ps1](references/RunReferences.ps1) | Runs the editor measurement / エディタで測る |
| [MeasurePackages.ps1](references/MeasurePackages.ps1) | Runs the Development and Shipping packages / パッケージ版で測る |
| [SpeedProbe.cpp](references/SpeedProbe.cpp) | C++ caller for the editor / エディタ用の呼び出し元 |
| [PackagedSpeedProbe.cpp.txt](references/PackagedSpeedProbe.cpp.txt) | C++ caller for packages (rename to SpeedProbe.cpp) / パッケージ用の呼び出し元(SpeedProbe.cpp に改名して使う) |
| [SpeedReferences.h](references/SpeedReferences.h) · [SpeedReferences.cpp](references/SpeedReferences.cpp) | C++ implementation measured / 測る C++ の実装 |
| [BuildSpeedGraph.cpp](references/BuildSpeedGraph.cpp) | Builds the Blueprint measured / 測る Blueprint を作る |
| [MoltSpeedTest.Build.cs](references/MoltSpeedTest.Build.cs) | Module rules of the test project / 測るプロジェクトのモジュール |
| [summarize_references.py](references/summarize_references.py) | Checks the logs and writes the CSV / ログを照合して CSV にする |
| [Editor.csv](references/Editor.csv) · [Development.csv](references/Development.csv) · [Shipping.csv](references/Shipping.csv) | Raw data / 生データ |
