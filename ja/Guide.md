# Molt ガイド

版: 0.4.1(UE 5.9、Win64、Wasmtime 51.0.0、wabt 1.0.38)

[1. 何ができるか](#1-何ができるか) / [2. まず動かす](#2-まず動かす) / [3. UI を作る](#3-ui-を作る) / [4. 仕組みと仕様](#4-仕組みと仕様) / [5. ビルドと配布](#5-ビルドと配布) / [付録 やりたい事から引く](#付録-やりたい事から引く) / [付録 困ったとき](#付録-困ったとき)

## 1. 何ができるか

UE のゲームプレイのクラスを Rust で書き、WebAssembly(wasm)にして、エディタを再起動せずに差し替える

| 売り | 中身 |
|---|---|
| 保存してすぐ変わる | `.rs` を保存すると自動でビルドされ、通れば次のフレームから動きが変わる。中身だけの変更で約 0.3 秒、props を足すなど形を変えて約 0.6 秒(見本の規模)。PIE 中でも同じ |
| 一手ごとに C++ のコンパイルが走らない | 書き換えるのは Rust だけ。C++ のビルドも Live Coding も使わない |
| 落ちない | Rust が panic しても wasm の中で止まり、エディタは落ちない。壊れた wasm は入れず、前の版が動き続ける。Rust から来た値(名前・クラス・物の番号)は UE に渡す前に確かめ、だめなら呼ばずに理由をログに出す |
| 本物の UE のクラス | レベルに置け、Blueprint と WBP の親にでき、詳細パネルで値を編集できる |
| 配布できる | パッケージは wasm を C にして EXE に組み込む(wasm2c)。実行中に機械語を作らない。Development と Shipping のパッケージ版で動く(Win64) |
| 混ざらない・切れる | Rust のコードはプラグインの wasm 1 つに入り、プロジェクトの C++ に混ざらない |
| 単体で成り立つ | Rust 側は外部のクレートに頼らない。同梱する第三者の物は Wasmtime だけ(エディタで使う)。パッケージには wabt の wasm2c のランタイムが組み込まれる(wasm2c は同梱した wabt のソースから作る) |
| 調べやすい | 本物のホストを通す自動の点検(`Tools/SelfTest.ps1`)と、関数ごとの時間の計測つき |

対象は UE 5.9(確かめたのは 5.9.0 のインストール版)、Win64、C++ プロジェクト。Rust は rustup で入れ、`rustup target add wasm32-unknown-unknown` を流しておく

| やりたい事 | 状態 |
|---|---|
| アクター・GameMode・HUD・UserWidget・セーブデータを Rust で書く | 確認済み |
| 当たり判定・トレース・タイマー・async | 確認済み |
| UI の見た目を WBP で作り、ボタン・チェックボックス・スライダーの操作を Rust で受ける | 確認済み |
| カードなどをドラッグ&ドロップで動かす | 確認済み(Shipping を含む) |
| UE のクラスを親にして書く(Object・Actor・ActorComponent・Pawn・Character・PlayerController・GameModeBase・HUD・SaveGame・StaticMeshActor) | 確認済み(見本の Class Gallery と点検) |
| Rust のクラスを親にして BP を作る | 確認済み(同上) |
| 既存の BP を親にして Rust のクラスを作る | 確認済み(同上) |

作っていない物は [未対応](#未対応) にまとめてある

### 主な制約

- プラグインが読む wasm は 1 つ。クラスは全部その中
- 親にできるのは、BP で継げる UE のクラスと BP(自作の C++ のクラスも `Blueprintable` なら)。UserWidget の子は UserWidget だけ
- 状態を置けるのは props だけ。Rust の型はフィールドを持てない。`static` は差し替えのたびに最初からになる
- Rust はゲームスレッドからだけ呼ばれる。1 回の呼び出しが 5 秒(既定)を超えると止められる(Rust から呼んだ UE の処理の時間も数える)
- 実行時の速さは C++ には及ばない。tick するアクターは C++ の 1.7〜2.3 倍で、BP と同じくらいの時間がかかる(Shipping のパッケージ版で計測)。UE を呼ぶたびに固定費が乗る(Shipping のパッケージ版で 1 回 5 ナノ秒前後、C++ の約 5 倍)。同じ動きの物が多いときは[1 か所でまとめて回す](#数の多い物を動かす)。エディタの中と、パッケージ版でも引数に構造体や配列がある UE の関数は固定費が大きいので、tick でよく呼ぶ物は[専用の口](#c-の関数を直に呼ぶ)にする
- Rust はゲームスレッドの 1 本で動く。スレッドと SIMD 命令は使えない
- パッケージ版(Development と Shipping)は、EXE に組み込んだ wasm を動かす。差し替え・行で止める・長すぎる呼び出しを止める、は無い
- プラグインは wasm を配らない。最初の wasm を作るのに Rust が要る

### 全体構成

![全体構成](figures/architecture.svg)

矢印は「使う側 → 使われる側」。太い 2 本が UE と Rust の境界。パッケージ版に入るのは MoltVM・MoltCore で、wasm は C にして MoltVM に組み込む(wasmtime.dll は入らない)。MoltEd(保存の見張り、差し替え、道具)と MoltBP(BP のメニューに Rust の fns を出すノード)は、エディタとエディタの `-game` だけ

## 2. まず動かす

### 導入

まっさらな Windows の PC から、Rust のクラスが動くまでの手順。上から順に進める

| 人 | やる手順 |
|---|---|
| プロジェクトに初めて Molt を入れる人 | 1〜7 の全部 |
| Molt が入ったプロジェクトに加わり、Rust を書く人 | 1〜3、5 のビルド、6、7 |
| Rust を書かない人・パッケージするだけの機械 | 1、2、5 のビルド、6、7(版管理の wasm で動く) |

**1. Unreal Engine を入れる**

- Epic Games Launcher を入れ、「Unreal Engine」の「ライブラリ」から、プロジェクトと同じ版のエンジンを入れる

**2. Visual Studio を入れる**

- Visual Studio Installer のワークロードで、「C++ によるデスクトップ開発」と「C++ によるゲーム開発」に印を付けて入れる
- UE の C++ プロジェクトに要る物と同じ。もう入っていれば飛ばす

**3. Rust を入れる(Rust を書く人だけ)**

1. <https://rustup.rs> から `rustup-init.exe` を落として実行する。黒い画面の問いは Enter(既定)で進める
2. 新しく PowerShell を開き、wasm 用のターゲットを足す

```powershell
rustup target add wasm32-unknown-unknown
```

3. 入ったかを確かめる。1 つ目は版の番号、2 つ目は `wasm32-unknown-unknown` を含む一覧が出ればよい

```powershell
cargo --version
```

```powershell
rustup target list --installed
```

- 入れた後は、開いているエディタと Epic Games Launcher を閉じて開き直す(Rust の場所は、起動したときにだけ読まれる)

**4. C++ プロジェクトにする(BP だけのプロジェクトだけ)**

- エディタの「ツール」→「新規 C++ クラス」で、クラスを 1 つ足す。プロジェクトのフォルダーに `Source` フォルダーがあれば、もう C++ プロジェクトなので飛ばす

**5. プラグインを置いてビルドする**

1. プロジェクトのフォルダー(`.uproject` のある所)に `Plugins` フォルダーを作り、`Molt` フォルダーごと入れる。`<プロジェクト>/Plugins/Molt/Molt.uplugin` がある形にする
2. `.uproject` を右クリックして「Generate Visual Studio project files」を選び、できた `.sln` を Visual Studio で開く
3. 構成を `Development Editor` にしてビルドする

- プラグインは既定で有効。`AdditionalPluginDirectories` で別の場所を指す形は、パッケージに入らない
- `.uproject` をダブルクリックし、「再ビルドしますか」に「はい」と答えても同じ

**6. エディタを開く**

- プロジェクト直下に `Molt` フォルダーができ、cargo が `Molt/game.wasm` を作る(初回 1〜2 分、2 回目から 1 秒ほど)。進み具合は右下に出る
- Rust の無い機械では何も作らず、版管理の `Molt/game.wasm` を読む

**7. 動いたかを確かめる**

- 「ウィンドウ」→「出力ログ」を開き、`LogMolt` で絞る。Rust のある機械では `LogMolt: loaded at startup` が出る
- 出ないときは [導入で止まる](#導入で止まる)

`Molt` フォルダーが、このプロジェクトの Rust の全部(プラグインの中は書き換わらない)

| 中身 | 何か | 版管理 |
|---|---|---|
| `Cargo.toml`・`game` | ワークスペースと、自分のクラスを書くクレート | 入れる |
| `sample`・`molt` | 見本と Rust 側の入口。プラグインを上げると上書きされる | 入れる。書き換えない |
| `game.wasm`・`game.shape` | 全員で使う wasm と [形の控え](#形の控え) | 入れる |
| `game.release.wasm`・`game.shipping.wasm`・`game.release.hash` | 出荷用の wasm(Shipping 用は別)と、元のソースの指紋([パッケージの手順](#パッケージの手順)) | 入れる |
| `target` | cargo の出力 | 入れない |

プラグインの Rust(`molt`)も直しながら使うプロジェクトは、`molt` を写さずにプラグインの物を直に読める

- `Molt/molt/Cargo.toml` に `[lib]` の `path = "../../Plugins/Molt/Rust/molt/src/lib.rs"` を書き、`Molt/.molt-plugin-version` を消す
- `Molt/molt` に残すのは、このプロジェクト用に書き出される `src/ue.rs` と `ue_skipped.txt` だけ。プラグインの側の `.rs` を保存しても、同じように差し替わる
- プラグインがプロジェクトの `Plugins` にあるときだけ使う(エンジンの側に入れたプラグインは、機械ごとにパスが違う)

見本のソースは `Molt/sample/src`、レベルと WBP はプラグインの Content(「プラグインコンテンツを表示」で見える)

| 見本 | ソース | GameMode | レベル |
|---|---|---|---|
| Shape Rush(ゲーム 1 本ぶん) | `arena.rs` | `ArenaMode` | `/Molt/ShapeRush/L_ShapeRush` |
| UI Playground(UMG のイベント) | `playground.rs` | `PlaygroundMode` | `/Molt/UIPlayground/L_UIPlayground` |
| Class Gallery(親にできるクラス) | `gallery.rs`・`blueprint_parent.rs` | `BP_GalleryMode` | `/Molt/ClassGallery/L_ClassGallery` |

下のコマンドの `UnrealEditor.exe` はエンジンの `Engine\Binaries\Win64`、`<.uproject>` はプロジェクトファイルのフルパス。エディタを閉じてから流す

### Shape Rush

見下ろしのアリーナで、球を動かして円錐を集め、追ってくる立方体を避ける

```txt
UnrealEditor.exe <.uproject> /Engine/Maps/Entry?game=/Script/MoltGame.ArenaMode -game -windowed -ResX=1280 -ResY=720
```

GameMode を `ArenaMode` にしたレベル(同梱の `L_ShapeRush`)を開くか、プロジェクトの既定の GameMode を `ArenaMode` にしても動く

WASD か矢印で動き、つかまった後は R でやり直す。キー入力は、ゲームの画面を 1 回クリックしてから届く(UE の仕様)

![Shape Rush の画面](figures/designer-02-shaperush.png)

| 番号 | 画面の物 | 起きること |
|---|---|---|
| 1 | 球(自分) | キーで動き、壁で止まる |
| 2 | 円錐 | 触れると SCORE が 1 増える。ログに `coin taken: score N` |
| 3 | 立方体(敵) | 触れると GAME OVER。最高点なら BEST が変わり、セーブされる。ログに `game over: score N best N` |
| 5 | 得点の行(UMG) | SCORE・BEST・TIME |
| 6 | 操作の説明と GAME OVER | HUD が画面に直接描く字 |

- 円柱(この画面には出ていない)に触れると、近くの敵が消える
- R を押すと得点が 0 に戻る。ログに `restarted`
- 左上の水色の行は、同じレベルに置いた Conveyor のデバッグ表示

起動の引数に `-MltDemo` を付けると、自分で動いて 2 回終わったら閉じる。通るとログに `demo: finished, quitting` が出て、各回の得点を名前に入れたセーブファイル(`ShapeRushDemo_round1_score...`)が残る。ログの出ない Shipping は、このファイルで見る

### UI Playground

```txt
UnrealEditor.exe <.uproject> /Engine/Maps/Entry?game=/Script/MoltGame.PlaygroundMode -game -windowed -ResX=1280 -ResY=720 -log
```

`-log` でログの窓が出る。画面の部品の名前は [画面と部品](#画面と部品) の図

| 順 | 操作 | ログの行(`ui event:` に続く) | 画面 |
|---|---|---|---|
| 1 | Click me を 1 回押す | `click total=1` | `Clicks: 1` |
| 2 | チェックボックスを 1 回押す | `toggle checked=true events=1` | `Checked: ON` |
| 3 | スライダーのつまみを運ぶ | `value <値> events=N` が何行か | `Value:` が変わる |
| 4 | カードをつかんで、何も無い所で放す | `drag start starts=1`、`drag cancelled cancels=1 card_in_zone=false` | カードは元の場所 |
| 5 | カードをつかんで、運んでいる間に Esc | `drag start`、`drag cancelled` | カードは元の場所 |
| 6 | カードを受け皿(DROP HERE)に放す | `drag start`、`drop accepted accepted=1 placed=true` | カードが受け皿の真ん中へ移る |
| 7 | 受け皿のカードをつかんで、受け皿の空いている所に放す | `drag start`、`drop rejected (the zone is full) rejected=1`、`drag cancelled ... card_in_zone=true` | カードは受け皿のまま |
| 8 | Remove and add again を押す | `readd requested` | 同じ画面が外れて出直す |
| 9 | Create a new widget を押す | `rebuild requested` | 新しい画面に替わる(`Widget #2`) |
| 10 | もう 1 回 Click me を押す | `click total=2` | 1 だけ増える |

- 1 回の操作で出る行は 1 行(スライダーは、動かしている間じゅう出る)。8 と 9 の後も、数えた値とカードの場所は残る
- スライダーは、棒の上を 1 回クリックしただけでは値が変わらなかった。つまみを運ぶ
- 画面が空で、ログに `UI Playground needs /Molt/UIPlayground/WBP_Playground...` の Error が出るときは WBP が無い。プラグインの `Content/UIPlayground` を、配布された物から入れ直す

### Class Gallery

親にできるクラスを 1 つずつ並べて、動いていることを見る

```txt
UnrealEditor.exe <.uproject> /Molt/ClassGallery/L_ClassGallery -game -windowed -ResX=1280 -ResY=720 -log
```

台が横に 11 個並ぶ。台 1 つが 1 項目で、その項目のクラスが動くと台が緑になる(灰 = まだ、赤 = 6 秒たっても動かなかった)。台の上の形は、その項目のクラスが自分で動かしている

| 項目 | 何を見ているか |
|---|---|
| Object・ActorComponent・Pawn・Character・PlayerController・Actor・GameModeBase・HUD・SaveGame | その UE のクラスを親にした Rust のクラスが作れて、イベントが来る(SaveGame は、書いて読み直した値が合う) |
| BlueprintChild | Rust のクラスを親にした BP(`BP_GalleryProp`)。BP で変えた既定値と BP で足した部品を持ち、BP の BeginPlay のグラフから Rust の fns を呼ぶ |
| BlueprintParent | BP(`BP_GalleryParent`)を親にした Rust のクラス(`GalleryHeir`)。BP の部品と BeginPlay の後に、Rust の `begin_play` が動く |

- ログに項目ごとの `GALLERY 名前 ok` と、最後に `GALLERY summary ok=11/11 missing=-` が出る。同じ 1 行がセーブ(スロット `ClassGallery`)にも残る。ログの出ない Shipping は、このファイルで見る
- 起動の引数に `-GalleryRun` を付けると、結果を出した後に自分で閉じる
- 確かめたのは、エディタの実行ファイル(`-game`)と、wasm2c で組み込んだ Development・Shipping のパッケージ版(12/7(月))。HUD は画面を描くときだけ動くので、`-nullrhi` で起動すると HUD の項目は緑にならない

### 最初のクラス

1. `Molt/game/src/lib.rs` を開き、下を書き加える

```rust
use molt::{load, uclass, Actor, Object, Rot, StaticMeshComponent};

uclass! {
    pub Spinner : Actor;
    props {
        speed: f64 = 90.0;
    }
    fns {
        begin_play();
        tick(dt: f32);
    }
}

impl Spinner {
    fn begin_play(self) {
        if let Some(shape) = self.add_component::<StaticMeshComponent>("Shape") {
            if let Some(mesh) = load::<Object>("/Engine/BasicShapes/Cube") {
                shape.set_static_mesh(mesh);
            }
        }
    }

    fn tick(self, dt: f32) {
        let mut rot: Rot = self.get_actor_rotation();
        rot.yaw += self.speed().get() * dt as f64;
        self.set_actor_rotation(rot, false);
    }
}
```

2. 同じファイルの最後にある `sample::with_classes!();` のかっこの中に `Spinner` を書いて保存する(`sample::with_classes!(Spinner);`)。右下に `Molt: reloaded in ... ms` が出る。ビルドが落ちたときは `build failed, the previous code keeps running` が出て、出力ログの `cargo:` の行に場所が出る
3. `Spinner` をレベルに置いて PIE を始める。立方体が回る
4. PIE のまま `rot.yaw += ...` の式か `speed` の初期値を書き換えて保存する。止めずに動きが変わる

## 3. UI を作る

UI の見た目は WBP で組み、Rust は部品を名前で引いて中身を入れる。Molt が決めているのは「親クラス」と「部品の名前と型」の 2 つだけ。位置・大きさ・色・字・フォント・絵・飾りの部品は WBP で自由に直せる。押したら何が起きるか、数え方、画面に出す字の中身は Rust の側

題材は見本の UI Playground(`/Molt/UIPlayground/WBP_Playground`、Rust は `Molt/sample/src/playground.rs`)

### 画面と部品

![UI Playground の画面と部品](figures/designer-01-screen.png)

| 番号 | WBP での名前 | 型 | Rust がすること |
|---|---|---|---|
| 1 | `ClickButton` | Button | 押されたら数を 1 増やす |
| 2 | `ClickCount` | TextBlock | `Clicks: N` を入れる |
| 3 | `Toggle` | CheckBox | 切り替えを受ける |
| 4 | `ToggleState` | TextBlock | `Checked: ON / OFF` と件数を入れる |
| 5 | `ValueSlider` | Slider | 値を受ける |
| 6 | `ValueState` | TextBlock | `Value: 0.00` と件数を入れる |
| 7 | `DropZone` | DropZone(Rust の UserWidget) | カードを受け入れる・断る |
| 8 | `Card` | Card(Rust の UserWidget) | つかんで運べる |
| 9 | `DragState` | TextBlock | カードの場所と件数を入れる |
| 10 | `ReaddButton` | Button | 同じ画面を外して出し直す |
| 11 | `RebuildButton` | Button | 画面を作り直す |
| 12 | `WidgetState` | TextBlock | 何枚目の画面かを入れる |
| 13 | `Backdrop`・`Title`・`Subtitle`・`TrayArea`・`TrayLabel` | Image・TextBlock | 何もしない(飾り) |

- 1〜12 は必須。名前と型を変えない・消さない。変えると WBP がコンパイルエラーになる
- ボタンの中の字(`ClickButtonText`・`ReaddButtonText`・`RebuildButtonText`)は飾りで、自由に直せる
- 外側の `Fit` → `DesignSize` → `Design`(Canvas)は、1280×720 の配置を画面に合わせて拡大・縮小する枠。部品は全部 `Design` の中にある
- `Card` と `DropZone` の中の色と字は Rust の側にある。WBP では位置と大きさだけを決める

### WBP の設定

- 開く前に、出力ログに `LogMolt: loaded at startup` が出ていること。`the shared wasm could not be loaded` が出ているときは、WBP を開いても保存しない(親のクラスを失う)
- 親クラス(Parent class)は `Playground` のまま変えない。違うと Rust は何もしない
- イベントをバインドする設定は WBP に無い。Rust が部品を名前で探してバインドするので、詳細の Events とグラフは空のままでよい
- 直した後は Compile を押す。足りない部品・型の違いは、`Molt:` で始まるエラーで出る
- この章の項目名は、エディタの英語の表示での名前。この版の実画面とは照らし合わせていない

### 変えてよい見た目と守る物

| 部品 | 直してよい項目(詳細パネル) | 触らない項目 |
|---|---|---|
| どの部品も | Slot の Position・Size、Render Transform、Render Opacity、重なりの順 | 名前(必須の 12 個) |
| TextBlock | Color and Opacity、Font、Justification。飾りの字は Text も | |
| Button | Style、中の TextBlock の字と色 | Events の On Clicked |
| CheckBox | Style | Events の On Check State Changed |
| Slider | Style、Slider Bar Color、Slider Handle Color | Events の On Value Changed |
| Image | Brush、Color and Opacity | |
| Card・DropZone | Slot の Position・Size | 中の見た目 |

- Rust が字を入れる TextBlock(番号 2・4・6・9・12)は、WBP の Text に何を書いても、起動するとすぐ Rust の字に替わる。色・フォント・位置は WBP のまま出る
- 飾りを必須の部品の上に重ねるときは、飾りの Visibility を Not Hit-Testable にする。受けるままだと、下のボタンが押せなくなる
- Slider の Min Value・Max Value・Step Size を変えると、Rust が受け取る値そのものが変わる
- 階層で、`Card` を `DropZone` より下(後)に置く。逆にすると、受け皿に入ったカードが裏に隠れる
- 数え方、字の中身(`Clicks: 3` の形)、受け入れの条件、カードの色と字、部品を足して動きを付けること、キーボードでの操作は、WBP だけでは変わらない。Rust を直す

直した後は、[UI Playground](#ui-playground) の表の順に触って確かめる。見た目を変えた WBP での確かめは行っていない

| 起きたこと | 原因 | 直し方 |
|---|---|---|
| コンパイルエラー `Molt: ...` | 必須の部品の名前か型が違う・消した | 名前と型を上の表に合わせる |
| ボタンを押しても行が出ない | 上に重ねた飾りがマウスを受けている | 飾りの Visibility を Not Hit-Testable にする |
| カードがつかめない | `Card` の上に別の部品が重なっている | 重なりの順を直す |
| 受け皿に放しても `drag cancelled` になる | `DropZone` が別の部品の下に隠れている、または放した場所が受け皿の外 | 重なりの順と位置を直す |

### 部品の名前と型の契約

Rust の側は、`UserWidget` を親にしたクラスの `widgets`(props と fns の間)に、要る部品を書く。UE の BindWidget / BindWidgetOptional と同じ考え方

```rust
uclass! {
    pub ScoreBoard : UserWidget;
    props { shown: String = String::new(); }
    widgets {
        score_text: TextBlock;
        hint: Option<TextBlock>;
    }
    fns { tick(dt: f32); }
}
// 使う側: self.score_text().set_text("12");  if let Some(hint) = self.hint() { ... }
```

- Rust の `score_text` と、WBP の `ScoreText` という名前の部品が対。型は、書いたクラスかその子
- WBP に部品が無いとエラー。`Option<T>` と書いた部品だけは無くてよい。型が違うと、どちらもエラー
- 書ける型は、`ue.rs` にある UMG のクラスと、`uclass!` で作った UserWidget(Rust の UserWidget を WBP の中に部品として置ける)
- 照合は、WBP のコンパイル時(コンパイルエラーになる)と、wasm の差し替え時(読み込まれている WBP を見て、LogMolt に Error)。パッケージ版では照合しない
- 無い部品のハンドルは、関数を呼んでも何も起きず、ログも出ない

### 自分の WBP を作る

1. Rust で、`UserWidget` を親にしたクラスを書いて保存する(上の `ScoreBoard`)
2. エディタで Widget Blueprint を作り、親クラスにその Rust のクラスを選ぶ
3. `widgets` のとおりの名前と型で部品を置いて、コンパイルする
4. Rust から作って出す

```rust
if let Some(board) = create_widget_of::<ScoreBoard>(*self, "/Game/UI/WBP_ScoreBoard") {
    board.add_to_viewport(0);
}
```

UE から呼ばれるのは、fns にこの名前で書いた関数

| fns | いつ |
|---|---|
| `construct()` | 画面に出るたびに 1 回 |
| `tick(dt: f32)` | 画面に出ている間、毎フレーム |
| `build_widget()` | WBP を挟まずに `create_widget::<T>(ctx)` で作ったときだけ、1 回。部品の木を Rust で組む |

`build_widget` の中では、`self.new_widget::<TextBlock>("ScoreText")` で部品を作り、`self.set_root(部品)` で木の根にする。`uclass!` で作った UserWidget も同じ形で部品にでき、その部品どうしのドラッグ&ドロップも動く。同じ名前で別の型の部品と、そのままでは置けない型(`PanelWidget` など UE の抽象クラス)は作らずに None を返す

文字のパスで読む WBP は、自動ではクックされない([パッケージの手順](#パッケージの手順))

### 標準 UMG のイベント

部品のデリゲートに、Rust の関数を `bind` でバインドする。バインドするのは `construct` の中

```rust
widgets {
    click_button: Button;
    toggle: CheckBox;
    value_slider: Slider;
}
fns {
    construct();
    on_click();
    on_toggle(checked: bool);
    on_value(value: f32);
}

fn construct(self) {
    let me = *self;
    self.click_button().bind("OnClicked", me, "on_click");
    self.toggle().bind("OnCheckStateChanged", me, "on_toggle");
    self.value_slider().bind("OnValueChanged", me, "on_value");
}
```

- 関数の引数は、デリゲートの引数と同じ並び・同じ型で書く。合わなければバインドせずに false が返り、何番目が違うかがログに出る
- `construct` は画面に出し直すたびに呼ばれるが、同じ組は 1 回しかバインドされない
- 部品が WBP に無いと、`bind` は false を返し、ログに `bind failed: ... the source or the target is gone` が出る
- ボタンの処理の中で、そのボタンがあるウィジェットを画面から外さない。印だけ付けて、次の tick で外す
- 受けた値は GameMode などの props に置き、使う側は tick でそれを読む。ウィジェットを作り直しても値が残る。出し直したときは、`construct` で `set_value` などを呼んで部品を props に合わせる
- ボタンを足すときは、Rust の `widgets`・fns・`construct` に 1 行ずつ足し、WBP に同じ名前の Button を置く。WBP に置くまでは、差し替えのたびに契約の Error が出る

バインドの決まりは [タイマーとデリゲート](#タイマーとデリゲート)

### WBP のアニメーションを再生する

動きは WBP のデザイナーのタイムラインで作り、Rust は名前で合図だけを送る

```rust
self.play_animation_named("Clear");     // WBP で付けた名前。頭から 1 回再生する
```

- 再生を頼めたら true。その名前のアニメーションが無いと false で、LogMolt に `play_animation_named: no animation named ...` が出る(必ずある動きに使う)
- 作っていなくてもよい動き(あれば鳴らす演出)は、`if let Some(anim) = self.animation("Deal") { self.queue_play_animation_forward(anim, 1.0, false); }` と書く。無くても Error は出ない
- 始まるのは次のフレーム。終わりの知らせは無いので、続きが要るときはアニメーションの長さの秒で `set_timer` を掛ける
- 止める・巻き戻す・速さを変えるときは、`self.animation("Clear")` で物を引いて、`ue.rs` の `stop_animation`・`reverse_animation`・`set_playback_speed`・`is_animation_playing` などに渡す
- 引けるのは、その画面の WBP に作ったアニメーションだけ。親の WBP の物と、WBP を挟まずに作った画面(`build_widget`)には無い
- 名前で引いて再生する形は、PIE と Shipping のパッケージ版で確かめた

### ドラッグとドロップを書く

UserWidget を、マウスでつかんで別の UserWidget に放す。始めるか・受け入れるかを Rust が決める。fns に、この名前と形で書く

```rust
fns {
    drag_start() -> bool;                      // 運ぶ側。左ボタンで押して動かすと呼ばれる。true で始まる
    drag_cancelled(payload: Option<Object>);   // 運ぶ側。受け入れられずに終わった
    drop(payload: Option<Object>) -> bool;     // 受ける側。自分の上で放された。true で受け入れ、false で断る
}
```

![ドラッグ中の画面](figures/designer-03-dragging.png)

ドラッグ中。1 は元のカードで、その場に残る(薄くしているのは Rust の `drag_start`)。2 はカーソルに付く写しで、UE が同じクラスで作り、元の部品の props の値を写す。3 は Rust が数えた件数

![受け皿に放した後の画面](figures/designer-04-dropped.png)

受け皿に放した後。1 はカードで、Rust の `drop` が置き場所を書き換えて濃さを戻した。2 のトレイは空で、写しは UE が片付ける。3 は Rust が書いた状態

- 運ぶ物(payload)は、ドラッグを始めた部品自身。`payload.and_then(|p| p.cast::<Card>())` で型を戻す
- 受け入れた後に部品をどこへ置くかは Rust が決める。見本は、カードの Canvas の置き場所を受け皿の真ん中へ書き換えている(`playground.rs` の `place_in_zone`)
- `drag_start` で自分が変えた見た目や props は、自分で戻す。キャンセルと拒否では `drag_cancelled` で、受理では `drag_cancelled` が来ないので `drop` の中で戻す
- 写しに props が写るのは `build_widget` の後・`construct` の前。props から見た目を作る処理は `construct` に置く
- 名前か形が違うと、ただの関数になって呼ばれない。エラーは出ない。`-> bool` を忘れない

受理・拒否・キャンセルの分かれ方は [ドラッグとドロップの仕様](#ドラッグとドロップの仕様)

## 4. 仕組みと仕様

### UE と Rust の役割

値と実物は UE が持ち、Rust はルール(関数の本体)だけを持つ。Rust の型は UE のオブジェクトを指すハンドル(Copy)で、続きが要る値は props に置く

| 物 | 持ち主 | wasm の差し替え・Rust が止まった後 |
|---|---|---|
| props の値 | UE のオブジェクト | 残る |
| タイマー・バインド済みデリゲート | UE | 残る(関数の名前でバインドしてある) |
| async(`spawn_task`)の途中 | wasm のメモリ | 全部消える |
| Rust の `static`・ヒープ | wasm のメモリ | 最初からになる |

アクター・部品・ウィジェットを壊すのは UE の関数(`destroy_actor`、`remove_from_parent`)。Rust の側に解放の手続きは無い

### イベントとデータの流れ

![UMG の入力から画面まで](figures/sequence-ui-event.svg)

UI Playground の「Click me」を押したときの流れ。Rust は UE 側の props を読み書きし、字の更新は次の tick で行っている(見本の作り)

- UE 側から見ると、Rust の fns は 1 つずつが本物の UE の関数。BP・タイマー・デリゲートは、相手が Rust だと知らずに呼ぶ
- wasm の差し替えと async の 1 歩は、フレームの頭で行う。Rust の関数の途中では入れ替わらない
- ハンドルは生ポインタではない。消えた物のハンドルで呼んでも落ちず、false / None / 0 の値が返る。Shipping 以外では、そのとき LogMolt に Warning が出る([呼んでも何も起きない](#呼んでも何も起きない))。`Option<T>` で受けると、消えた物は None になる
- `obj.cast::<T>()` は `uclass!` の型へ、`obj.cast_ue::<T>()` は UE のクラスへ、確かめて読み替える。BP で作ったクラスかどうかは `obj.cast_class::<T>("クラスのパス")`(T は受ける型)。`or_null::<T, _>(option)` は `Option` のハンドルを、None なら「無い」のハンドルにして返す(「無い」への呼び出しは何もしない)。「無い」を渡すときは `Object::NULL`

UE の型との対応(props、fns の引数と戻り値、UE の関数の包みで同じ)

| Rust | UE |
|---|---|
| `bool` | bool |
| `i32` | int32、uint8・int8・int16・uint16、どの enum か分からない整数とビットフラグの enum |
| `i64` | int64・uint32・uint64 |
| `f32` / `f64` | float / double |
| `String` | FString・FName・FText・ソフト参照(相手の型で決まる。Rust の props は FString)。ソフト参照(TSoftObjectPtr・TSoftClassPtr)は、指す先のパスの文字(`/Game/Meshes/SM_Big.SM_Big`)。空の文字は「指していない」 |
| `Vec3` / `Rot` / `Color` | FVector / FRotator(度)/ FLinearColor |
| `Actor` などのハンドル、`Option<ハンドル>` | UObject のポインタ、弱い参照 |
| `ue.rs` の構造体(`HitResult`・`Vector2D` など) | USTRUCT(運べない型・エディタだけ・廃止の項目は出ない) |
| `ue.rs` の enum(`ECollisionChannel` など) | UENUM(値で渡る) |
| `Vec<T>` | TArray・TSet(TSet の順番は UE の中の並び) |
| `HashMap<K, V>` | TMap(キーは整数・bool・文字列・ハンドルだけ) |

型は UE 側のプロパティの型と照らす。合わない呼び出し・バインドは行わず、理由を LogMolt に出す

### クラスの定義

書き方の例は [最初のクラス](#最初のクラス)

- `uclass!` 1 つが、UE のクラス 1 つになる。パスは `/Script/MoltGame.<型の名前>`。UE 側の名前は PascalCase(`set_speed_from_bp` → `SetSpeedFromBp`)
- クラスは `game/src/lib.rs` の `sample::with_classes!(...)` に並べる。並べ忘れたクラスは UE に出ない(エラーは出ない)。見本を外すときは、この行を `molt::module!(...)` に替える。どちらも wasm に 1 つだけ書く
- 型の名前は wasm の中で重ならないこと(別のモジュールの同じ名前も重なる)。見本と同じ名前(Card・Wall など)を付けると、見本のアセットはそのクラスを親にする
- 1 つのクラスの中で、UE の名前にすると同じになる props・fns は書けない(`set_speed` と `set__speed`、`tick` と `Tick`。UE の名前は大文字と小文字を区別しない)
- 上の 2 つに当たる wasm は入らず、前の版が動き続ける。LogMolt に `shape could not be read: ...` と、重なった名前が出る
- props は `名前: 型 = 初期値;`。読むのは `self.名前().get()`、書くのは `self.名前().set(v)`。UE の本物のプロパティで、詳細パネルで編集でき、BP から見え、レベル・アセット・セーブに保存される。BP の右クリックのメニューで、そのクラスのピンから引くと Variables > Molt に Get・Set が出る(ほかの BP からも読み書きできる)。Rust のクラスを親にした BP では、My Blueprint の歯車 > Show Inherited Variables で変数の一覧にも出る。BP が使っている props を消すと、その BP は「property ... could not be found」のコンパイルエラーで止まる
- 初期値は構造体・配列・マップも書ける。ハンドルの props は、props の行には初期値を書けない(None)。クラス・アセットを指す初期値は、下の `defaults` に書く
- ハンドルの props に入れている間、相手は GC で消えない
- 親のクラスと同じ名前の props は作られず、LogMolt に `hides a property of the parent class` が出る
- 親から受け継いだプロパティのクラスのデフォルトは、クラスの行の次(`implements` の後)の `defaults { "名前" = "値"; }` で変える(BP のクラスのデフォルトで親の値を変えるのと同じ)。自分の props も名前で書ける(`"icon" = "/Game/UI/T_Icon.T_Icon"`)。`defaults { "InitialLifeSpan" = "5.0"; "bCanBeDamaged" = "False"; }`
  - 名前は UE のプロパティの名前(`InitialLifeSpan`・`DefaultPawnClass`。親の BP の変数なら BP に出ている名前)。値は UE の文字の形で、詳細パネルの値を右クリックでコピーした形。クラスとアセットは「参照をコピー」の形
  - 置いた実物はその値で始まる。実物ごとに変えた値は残る。GameMode の `DefaultPawnClass` のように、BeginPlay より前に読まれる値もここに書く
  - 名前が無い・値が読めない行は、LogMolt に `defaults: ...` が出てその行だけ飛ぶ。コンポーネントを指すプロパティと、コンポーネントの中の値(CharacterMovement の MaxWalkSpeed など)は書けないので、`begin_play` で入れる
  - クラスとアセットの値は、Molt がクラスを作るとき(起動時と、形が変わる差し替えのたび)に読み込まれる。`defaults` を変えるのは、形が変わる差し替えになる
- fns は `名前(引数: 型, ...) -> 戻り値の型;`。戻り値は値 1 つか、2〜4 個の組(`-> (bool, Vec3)`)。組は、UE から見ると出力のピンが同じ順に並んだ関数になる(BP の関数の出力と同じ形。名前は Out1・Out2…で、インターフェースの実装・親の関数の上書きならその関数の出力の名前)。参照で返す引数と `options_enum!` の型の引数は書けない。引数は合わせて 32 マスまで(`Vec3`・`Rot` は 3、`Color` は 4、ほかは 1)

fns に下の名前と形で書いた関数は、UE のイベントから呼ばれる。ほかは、UE(BP のノード・タイマー・デリゲート)から呼べる関数になる。BP の右クリックのメニューに出て、保存するとすぐ増える・消える。UE の親のクラスの関数と同じ名前の fns は、親の関数の項目から呼ぶ

| 親 | UE から呼ばれる fns |
|---|---|
| Actor か ActorComponent の子(Pawn・Character・GameModeBase・StaticMeshActor など) | `begin_play()`、`tick(dt: f32)`、`end_play()` |
| `Hud` の子 | 上の 3 つと `draw_hud()`。キャンバスへの描画(`draw_text` など)は `draw_hud` の中でだけ効く。`canvas_size()` は、描く座標の右下の端(幅, 高さ)を返す。`draw_hud` の外では None |
| `UserWidget` | `build_widget()`、`construct()`、`tick(dt: f32)`、ドラッグ&ドロップの 3 つ |
| `GameInstanceSubsystem`・`WorldSubsystem`・`LocalPlayerSubsystem`・`EngineSubsystem` | `initialize()`、`deinitialize()`。GameInstance と World の物は `tick(dt: f32)`、World の物は `world_begin_play()` も([Subsystem とコマンド](#subsystem-とコマンド)) |

- 名前か形が表と違うと、ただの関数になり、イベントでは呼ばれない(エラーは出ない)
- `begin_play` などは、親の BP のイベント(ReceiveBeginPlay など)を上書きして受ける。表に無い BP のイベントも、UE の名前をスネークケースにした fns で受けられる(`receive_actor_begin_overlap(other: Option<Actor>)`)。自作の C++ のクラスに `BlueprintImplementableEvent` を足せば、それも受けられる
- `tick` を書いたクラスだけ Tick が回る
- 親の UE のクラスの関数と同じ名前の fns は、引数を同じ並びで書く。型は Rust で受けられる型でよい(byte は `i32`、Name・Text は `String`、クラスは `Option<Object>`)。Rust に運べない型の引数は書かずに飛ばす
- 親の UE のクラスの関数と同じ名前(UE の綴りにして同じ)で形が違う fns は、UE から呼べる関数にならず、LogMolt に `has the same name as the UE function ... Rename it` が出る

### 継承

向きが 2 つある

![継承の 2 つの向き](figures/inheritance.svg)

| 向き | 書き方 | 挙動 |
|---|---|---|
| UE の親クラスを継ぐ | `名前 : 親;` の親に、BP で継げる UE のクラス(`ue.rs` の型) | 親の UE の関数は `self.` でそのまま呼べる |
| Rust のクラスを継ぐ | 親に、`uclass!` で作った型 | 子に同じ名前の関数が無いイベントは、親の関数が呼ばれる。同じ名前を書くと子の方が呼ばれる。呼ばれるのは 1 つだけ |
| Rust のクラスを親にして WBP・BP を作る | エディタで、親クラスに Rust のクラスを選ぶ | 見た目は WBP、動きは Rust |
| 既存の BP を親にして Rust のクラスを作る | `blueprint_parent!` と `uclass!` | BP の部品・変数の既定値はそのまま働く。BP の BeginPlay などのグラフは、Rust から親の関数を呼んだ所で動く |

- BP で継げないクラス(関数ライブラリなど)を親に書くと、Rust のコンパイルエラーになる。関数ライブラリは [関数ライブラリ](#関数ライブラリ) の `ulibrary!` で作る
- 親のクラスの性質(設定ファイルから値を読む Config、レベルに置けない NotPlaceable など)は、BP の子と同じく継ぐ。設定ファイルから値を読む親なら、Rust のクラス自身の節 `[/Script/MoltGame.名前]` に書いた値も読む。節に無い値は親の値になる。Rust の props は設定ファイルから読まない
- Rust のクラスを親にした BP が BeginPlay などのイベントを自分で書くと、BP 同士の親子と同じく、Parent のノードで親を呼ばない限り Rust の関数は動かない。新しく作った BP には UE が Parent のノードを置く。呼んでいないと BP のコンパイルで警告が出る
- 親の分も動かしたいときは、子の関数から親の関数を呼ぶ。呼ばなければ親の分は動かない。親が Rust のクラスなら `Brute::begin_play(self.0)`、BP なら `blueprint_parent!` の型の `EnemyBase::begin_play(self.0)`(`begin_play`・`tick`・`end_play`・`draw_hud`)。Rust の親は、クラスの並びで子より先に書く
- 親の BP が自分で作った関数は、同じ名前・同じ形の fns を書くと上書きになる(名前は、空白・`_`・大文字小文字だけが違ってもよい。BP の「Take Hit」は `take_hit`。BP の「関数をオーバーライド」と同じ。親の BP のグラフや UE がその名前で呼ぶと、Rust の関数が動く)。出力は戻り値に書く(2〜4 個なら組)。形が違うと上書きにならず、LogMolt に `has the same name as the UE function ... Rename it` が出る
- 上書きの中から親の分を動かすのは `parent_fn!(self, "/Game/Enemies/BP_EnemyBase", "TakeHit", (5) -> i32)`(BP の「Parent: 関数名」のノード)。書き方と戻りは `bp_fn!` と同じで、`bp_fn!` は一番下の上書きを、`parent_fn!` は書いたクラス(そこに無ければさらに上)の関数そのものを動かす。C++ のクラスの BlueprintNativeEvent なら C++ の中身が動く(`parent_fn!(self, "/Script/Engine.Character", "OnJumped", ())`)。クラスに自分自身を書くと、自分の上書きがもう一度呼ばれて終わらない
- BeginPlay などの順番は、BP 同士の親子と同じく、親を呼んだ所で決まる。Rust の `begin_play` は BP のイベントの上書きとして動くため。BP は Parent のノード、Rust は親の関数を、先頭に置けば親から子へ動く。例えば C++ > BP1 > Rust1 > BP2 > Rust2 で全部が先頭で親を呼ぶなら、BP1 のグラフ → Rust1 → BP2 の Parent より後の節 → Rust2
- Rust のクラスを親にした WBP は、親のクラスの名前を変える・並びから外すと、親を失う。その状態で保存しない
- Rust のクラスを親にした BP を置いた物は、形を変える差し替え(props・fns の増減)で、BP の変数に実行中に入った値が既定値に戻る。Rust の props は残る。差し替えをまたいで持ちたい値は props に置く
- WBP を親にした Rust のクラスは作れない(作っても WBP の部品が出ない)。LogMolt に `parent ... cannot be used: 理由` が出て、そのクラスだけ作られない。逆向きの「Rust のクラスを親にした WBP」を使う

既存の BP を親にする

```rust
blueprint_parent!(pub EnemyBase: Actor = "/Game/Enemies/BP_EnemyBase");

uclass! {
    pub Brute : EnemyBase;
    props { }
    fns { begin_play(); }
}

impl Brute {
    fn begin_play(self) {
        EnemyBase::begin_play(self.0); // 親の BP の BeginPlay のグラフ。書かなければ動かない
    }
}
```

- 親の BP は、BP で継げる物なら何でもよい(WBP は除く。Rust のクラスを親にした WBP は別の形で、[UI を作る](#3-ui-を作る)のとおり)
- 2 つ目(`Actor`)は、その BP が継いでいる UE の型。パスは BP のアセットのパス([パスの書き方](#パスの書き方))
- できるのは BP の子の新しいクラス(`Brute`)で、BP そのものは変わらない。Rust の処理が要る所では `Brute` を置く・出す。クラスの並びに書くのは `Brute` だけ
- BP の変数は `ue_prop!(self, "<BP のクラスのパス>", "変数名", 型)` で読み書きする
- 親の BP をコンパイルし直すと、Rust のクラスは作り直され、置いてある物は置き直される
- パスに BP が無いときは、Rust のクラスは作られず、LogMolt に `parent ... cannot be used: 理由` が出る
- BP が自分で作った関数とカスタムイベントは `bp_fn!` で呼ぶ。名前は BP に出ているとおりに書く(空白もそのまま。変数で渡してもよい)。引数は BP の入力の順に値で、戻り値の型は `->` の後に書く。戻り値は BP の出力(複数なら出力の順の組)

```rust
let score = bp_fn!(self, "/Game/Enemies/BP_EnemyBase", "AddScore", (5, "boss".to_string()) -> i32); // Option<i32>
bp_fn!(self, "/Game/Enemies/BP_EnemyBase", "Flash", ());                                            // 呼べたかの bool
```

  - 相手が消えた・関数が無い・引数の数が合わないときは、呼ばずに `None` か `false`。理由は LogMolt に出る
  - 確かめるのは引数と戻り値の数だけ。型が違っても数が合えば呼ばれ、値が化ける。型は BP の関数に合わせる
  - 文字列は `String` で渡す
  - 戻り値や出力が Rust に運べない型の関数も呼べる。その値は捨てられる(`->` に書かない)。`ue.rs` に出ていない C++ の関数(`UserWidget` の PlayAnimation など)を、クラスのパスと名前で呼ぶのに使える

### UE の関数を呼ぶ

BP に公開された UE の関数を、Rust の関数として呼べる(`Molt/molt/src/ue.rs`。手では直さない)

```rust
let (found, hit) = KismetSystemLibrary::line_trace_single(*self, start, end, ETraceTypeQuery::TraceTypeQuery1, false, &ignore, EDrawDebugTrace::None, false, Color::WHITE, Color::WHITE, 0.0);
ue_prop!(player, "/Script/Engine.PlayerController", "bShowMouseCursor", bool).set(true);
```

- 名前は snake_case で、先頭の `K2_` は取れる。文字列は `&str`、配列は `&[T]`、構造体は `&T`、enum は `ue.rs` の enum(どの enum か分からない物は `i32`)で渡す
- 画面に出す字を、文字列表(String Table)の参照で渡すには `molt::loc("Factory", "Label_X")`(`self.name_text().set_text(&molt::loc("Factory", "Label_X"));`)。普通の `&str` は、その場の字で入る(言語を替えても変わらない)。`loc` の文字は、遊び手が言語を替えると UE が表から引き直す。FText を受ける所だけで使い、FString・FName・ログには渡さない
- 参照で返す引数は戻り値に入る(戻り値、参照で返す引数の順の組)。戻り値の無い関数は、呼べたかどうかの bool が返る
- 関数が無くプロパティでしか触れない設定は `ue_prop!`。クラスのパスは、引数で受けた物など、呼ぶたびに違ってよい
- C++ の UPROPERTY は、BP に見せていなくても(Config だけの物も)`ue_prop!` で読み書きできる。DeveloperSettings の値は、クラスの初期値の物を `load` で引いて渡す(`load::<Object>("/Script/<モジュール名>.Default__<クラス名>")`)。書いて変わるのはメモリの中の値だけで、ini には保存されない
- BP で中身を差し替えられる C++ の関数(BlueprintNativeEvent)は、呼んだ物の BP・Rust の差し替えが動く(UE が C++ から呼ぶときと同じ)
- インターフェース・デリゲートを引数に取る関数などは出ない。理由は `Molt/molt/ue_skipped.txt`
- ソフト参照(TSoftObjectPtr・TSoftClassPtr)の引数・戻り値・変数は、指す先のパスの文字で行き来する。読み込むのは `load`(その場で)か `load_async(パス).await`(裏で)
- `ue.rs` の構造体の `Default::default()` は、UE でその構造体を作りたての値(`Transform` は拡縮 1、`HitResult` の `time` は 1)。`Vec3`・`Rot`・`Color` は 0
- 乱数のストリーム(`RandomStream`)を受ける関数は、進んだストリームも返す(`let (value, stream) = KismetMathLibrary::random_float_from_stream(&stream);`)。返った物を次に渡す。渡さなければ同じ数が出続ける
- 呼べるかどうかは、UE のリフレクションに乗っているかで決まる(テンプレートかどうかではない)。乗るのは UFUNCTION と BP で作った関数で、TArray・TSet・TMap の引数も [イベントとデータの流れ](#イベントとデータの流れ) の型の対応の表の型で渡る。BP の関数(`bp_fn!`)も同じ
- UFUNCTION でない C++ の関数は呼べない。UFUNCTION(BlueprintCallable)を付けるか、[専用の口](#c-の関数を直に呼ぶ) で包む。専用の口は配列・マップを運べない
- TMap のキーが構造体(`FVector`・`FGameplayTag` など)の関数は出ない。BP の Map で構造体をキーにした関数も、`bp_fn!` で呼べない
- 呼べるクラスは、プロジェクト設定の Binding Classes の物。既定の `*` は、エンジン・有効なプラグイン・ゲームのモジュールの、パッケージ版にもあるクラスの全部(エディタ専用のクラスは入らない)
- 構造体と enum は、UE の関数が使う物のほか、このプロジェクトの BP の変数にできる物(BlueprintType)が入り、props・fns の型にできる。このプロジェクトの物(ゲームのモジュール・プロジェクトの Plugins のプラグイン・エディタで作った構造体と enum)は `ue_project` に、エンジンの物は `molt` の `ue.rs` に入る。エンジンの物で関数が使っていない物は、Binding Classes に個別に書く(`/Script/Engine.AlphaBlend`)。enum の props・fns は、BP ではその enum のプルダウンになる
- ゲームの Rust では `use ue_project::*;` で、このプロジェクトの型と `molt` の物の両方が使える
- `molt.BpToRust` の下書きも、ワークスペースに `ue_project` があれば `use ue_project::*;` で始まる(エディタで作った構造体・enum を使う BP のため)。無ければ `use molt::*;`
- `ue.rs` の enum の項目名は UE の名前のまま(`ECollisionChannel::ECC_Pawn`)。Rust の名前にできない記号は `_`、日本語などは文字コード(ステージ → `u30B9_u30C6_u30FC_u30B8`)、予約語と重なる名前は後ろに `_` が付く。直した後に名前が重なった項目は、どれにも値が付く(`Wide_Shot_5`・`Wide_Shot_6`)。名前は項目の並びに依らないので、C++ で項目を足しても今ある名前は変わらない(重なる項目を足したときは名前が変わり、Rust のコンパイルで止まる)。UE の値は `value()`、値からは `from_value()`、`i32` が要る所へは `i32::from(値)`。`ue.rs` が知らない値(C++ で足したばかりの項目)は最初の項目として読む
- エディタで作った構造体・enum(User Defined Struct・User Defined Enum)は、エディタで付けた名前で入る。項目名は snake_case。直した後に名前が重なった項目は、どれにも中の名前から作った印が付く(`hit_points_7eb9`)
- このプロジェクトの型を変えると、エディタが `ue_project` を書き直してビルドする。見るのは起動時・Live Coding の後・構造体と enum のアセットの保存。変わった型の名前は右下とログ(LogMolt)に出る。Rust が消えた項目を使っていれば、そのビルドが止まる(前の動きのまま)。作り直すのは `ue_project` から先だけで、1 秒かからない
- プラグインを足した・エンジンを上げた・Molt を上げた・Binding Classes を変えたときは、コンソールで `molt.GenBindings` を流す。C++ のビルドは要らない。`ue.rs` が変わった直後の 1 回だけ、cargo に 1〜2 分かかる
- `molt.GenBindings` が書くのは、流したときに読み込まれているモジュールのクラス。エディタで開いた画面や有効にした機能でモジュールが増えていると、流すたびに `ue.rs` のクラスが少し増えることがある(プラットフォームの設定やエンジンのテスト用のクラスなど)。増えた分は動きに害が無いが、版管理の差分になる。要る型が増えていなければ、`ue.rs` と `ue_skipped.txt` を元に戻してよい
- `ue_project` が無かった版で作ったワークスペースは、`game/Cargo.toml` の `[dependencies]` に `ue_project = { path = "../ue_project" }` を足す
- Rust だけが使う、エディタで作った構造体・enum は、どのアセットからも参照されないとパッケージに入らない(確かめていない)。そのフォルダーを「常にクックするフォルダー」に入れる
- 一覧で絞るときは `*` を消し、`/Script/Engine.KismetMathLibrary` の形で並べる。構造体・enum も同じ形で並べられる(`/Script/Engine.HitResult`)

作る・探す入口

| 入口 | すること |
|---|---|
| `spawn::<T>(ctx, 位置)` / `spawn_class::<T>(ctx, クラス, 位置)` | `uclass!` のクラス / UE のクラスを置く。クラスは、パスの文字(`"/Game/BP_Enemy"`)か、クラスを入れた変数(`Option<Object>` の props・`class_of` の結果)。変数が空なら None |
| `spawn_with::<T>(ctx, 位置, \|it\| { ... })` / `spawn_class_with::<T>(ctx, クラス, 位置, \|it\| { ... })` | 置く前に値を入れる(BP の Expose on Spawn)。`{ ... }` は、物ができた後・コンストラクションスクリプトと BeginPlay の前に 1 回呼ばれる。置けなかったときは呼ばれず None。`spawn` の後に入れた値は `begin_play` に間に合わない |
| `actor.add_component::<T>("名前")` | コンポーネントを足す。そのままでは置けない型(`PrimitiveComponent` など UE の抽象クラス)は足さずに None |
| `actor.add_component_with::<T>("クラスのパス", "名前", 親, &[("プロパティ", "値")])` | 設定つきで足す。値は UE の書き方(詳細パネルでコピーした形)で、世界に現れる前に入る。親が `Object::NULL` ならルートに付き、ルートが無ければこれがルートになる。無い名前・読めない値はその 1 つだけ飛ばしてログに出す |
| `actor.add_component_at::<T>(..., &transform)` | 同じ物に、親から見た場所を足した形。場所も現れる前に入るので、Mobility が Static のコンポーネントも置ける |
| `create_widget::<T>(ctx)` / `create_widget_of::<T>(ctx, クラス)` | UserWidget を作る。クラスの渡し方は `spawn_class` と同じ |
| `new_object::<T>(持ち主)` / `new_object_of::<T>(持ち主, クラス)` | Object を親にしたクラスの実物を作る。クラスの渡し方は `spawn_class` と同じ。持ち主が消えると一緒に消える。Actor のクラスは作らずに None(`new_object failed ...`)。Actor は `spawn`・`spawn_class` で置く |
| `load::<T>("パス")` / `exists("パス")` | 読む(無ければ None と Error 1 行)/ 読み込まずに有無だけを見る |
| `class_of::<T>()` | `uclass!` のクラスそのもの。TSubclassOf を受け取る関数に渡す |
| `class_default(クラス)` | クラスのデフォルトの物(BP の Get Class Defaults が読む物)。クラスは `load`・`class_of`・クラスを入れた変数の値。変数は `ue_prop!` で読む。読むための口で、ここへ書くと後から作る物すべての初期値が変わる |
| `table_row::<行の構造体>(表, "行の名前")` | データテーブルの行を 1 つ読む(BP の Get Data Table Row)。`Option` で返り、行が無い・表でない物を渡した・型が表の行の構造体でもその親でもないときは `None`(型が合わないときは LogMolt に Warning)。行の構造体は `ue.rs`・`ue_project` の型。読むたびに行を丸ごと写すので、毎フレーム同じ行を読むなら値を持っておく |

`ctx` は、どの世界かを決める物。自分(`*self`)でよい。作れなければ None が返り、LogMolt に理由が出る

#### パスの書き方

アセットと Blueprint のクラスは、コンテンツブラウザで見える場所と名前で書く

| 指す物 | 書き方 |
|---|---|
| アセット(メッシュ・マテリアルなど) | `/Game/Folder/Name`。エンジンの物は `/Engine/...`、プラグインの物は `/プラグイン名/...` |
| Blueprint・Widget Blueprint のクラス | 同じ形(`/Game/UI/WBP_ScoreBoard`) |
| C++ のクラス | `/Script/モジュール名.クラス名`(`/Script/Engine.PlayerController`) |

- UE の書き方(`/Game/Folder/Name.Name`、Blueprint のクラスは `/Game/Folder/Name.Name_C`)でも同じ物が引ける。エディタの「参照をコピー」で取ったパスは、そのまま貼ってよい
- `load` に Blueprint のパスを書くと、クラスではなくアセットの方を読む。クラスが要る所(`spawn_class`・`create_widget_of`・`blueprint_parent!`・`ue_prop!`)は、同じパスでクラスを引く

### C++ の関数を直に呼ぶ

BP に出ていない C++ の関数と、tick で何度も呼ぶ物は、専用の口で直に呼ぶ。C++ と Rust に同じ名前と型を 1 行ずつ書く。エディタでは、`ue.rs` の関数がリフレクションを通るぶん、専用の口の方が軽い。パッケージ版では、専用の口は C++ の関数をそのまま呼ぶ形でビルドされる(`String` を運ぶ口だけは、エディタと同じ道を通る)

```cpp
// ゲームのモジュールの .cpp。Build.cs の依存に MoltCore を足す
#include "MLT_Host.h"
MLT_HOST(my_speed, [](const AActor* Actor) -> double { return Actor->GetVelocity().Size(); });
```

```rust
molt::host! { fn my_speed(actor: Actor) -> f64; }

let speed = my_speed(*self).unwrap_or(0.0);
```

- 型は bool・i32・i64・f32・f64・`Vec3`(FVector)・`Rot`(FRotator)・`String`(FString)・ハンドルの型(UObject の子のポインタ)
- 戻り値は `Option`。引数の物が消えた・型が違うときは C++ を呼ばずに None。戻り値の無い口は呼べたかどうかの bool
- 名前と型が C++ と合わない wasm は読み込まず、前の版が動き続ける。LogMolt に両方の型が出る
- C++ の口を足す・変えるときは、エディタを閉じて C++ をビルドする。Rust 側は今までどおり保存で差し替わる
- C++ のラムダは何も捕まえない物だけ。名前の頭の `molt_` はプラグインが使う
- よく使う物はプラグインが持っている。Actor の `location`・`set_location`・`rotation`・`set_rotation`・`set_location_rotation`・`add_offset`・`forward`・`right`・`up`・`velocity`、SceneComponent の `location`・`set_location`

### タイマーとデリゲート

```rust
self.set_timer("spawn_chaser", 2.5, true);                    // 関数名、秒、繰り返すか
self.clear_timer("spawn_chaser");
shape.bind("OnComponentBeginOverlap", *self, "on_touch");     // デリゲートの名前、受ける物、関数名
shape.unbind("OnComponentBeginOverlap", *self, "on_touch");   // bind と同じ組で外す
shape.unbind_all("OnComponentBeginOverlap");                  // そのデリゲートの相手を全部外す(BP でバインドした相手も)
```

- どちらも関数の名前でバインドするので、wasm を差し替えても残る。戻り値は、バインドできたかどうか
- タイマーが呼ぶのは、自分の fns にある、引数も戻り値も無い関数。あると掛けずに false が返り、LogMolt に `set_timer failed ...` が出る。同じ関数に掛け直すと、前の分は消える
- UE のタイマーのハンドルが要るときは `let handle = self.set_timer_handle("spawn_chaser", 2.5, true);`(BP の Set Timer by Event の戻り値)。本物のハンドルなので、`KismetSystemLibrary` のハンドルを取る関数にそのまま渡せる: `is_timer_active_handle(self, &handle)`・`pause_timer_handle`・`un_pause_timer_handle`・`get_timer_remaining_time_handle`・`clear_and_invalidate_timer_handle(self, &handle)`(止めて、無効になったハンドルを返す)。掛かっている物のハンドルは `self.timer_handle("spawn_chaser")` でも取れ、掛かっていなければ無効(`handle` が 0)
- 秒数は 0 より大きい数。0 以下と NaN は掛けずに false が返り、LogMolt に `set_timer failed: ... The seconds must be above 0` が出る(UE は 0 以下を「タイマーを消す」と読むため)。止めるのは `clear_timer`
- デリゲートが呼ぶのは、fns にあり、引数がデリゲートと同じ並びの関数。型は [UE の型との対応](#イベントとデータの流れ) の表で書く(enum は `ue.rs` の enum か `i32`、uint8 は `i32`、FName・FText は `String`)。合わなければバインドせず、LogMolt に `bind failed: デリゲート -> 関数: 理由` が出る
- 同じ組を 2 回バインドしても、呼ばれるのは 1 回
- RPC の fns(`server` など)にバインドできるのは、引数のメモリの形まで同じデリゲートだけ。enum class・`i32` で受ける uint8 と enum・FName・FText の引数があるときは、ふつうの fns で受けて、そこから RPC を呼ぶ
- 外すのは `unbind`(BP の Unbind Event)と `unbind_all`(Unbind All Events)。バインドしていない組を外しても何も起きず true。相手か受ける物が消えている・デリゲートの名前が無いときは false で、LogMolt に `unbind failed ...` が出る。外した組は、wasm を差し替えても戻らない

### イベントディスパッチャー

```rust
uclass! {
    pub Enemy : Actor;
    props { hp: i32 = 10; }
    fns { hit(damage: i32); }
    events {
        died(score: i32);
    }
}

impl Enemy {
    fn hit(self, damage: i32) {
        self.hp().set(self.hp().get() - damage);
        if self.hp().get() <= 0 {
            self.died(100); // バインド済みの相手を全部呼ぶ(Broadcast)
        }
    }
}
```

- `events` の 1 行が、BP の Event Dispatchers と同じ物(Died)になる。BP の右クリックのメニューで、そのクラスのピンから引くと Bind Event to Died・Assign Died・Call Died・Unbind が出る。レベルに置いた物は、レベルブループリントの Add Event for <置いた物の名前> にも出る
- Rust から知らせるのは、イベントと同じ名前の関数。バインド済みの相手が無くても true、self が消えていれば false
- Rust で受けるのは `bind`(`other.bind("Died", *self, "on_enemy_died")`)。決まりは上のタイマーとデリゲートと同じ
- BP で作ったクラスのイベントディスパッチャーを Rust から知らせるのは `call_event!(相手, "クラスのパス", "名前", (引数, ...))`(BP の Call)。`molt::call_event!(door, "/Game/BP_Door.BP_Door_C", "OnOpened", (3, true))`。引数はディスパッチャーの入力と同じ並びで書く。届くのは BP と `uclass!` の events で、C++ で宣言したデリゲート(OnActorBeginOverlap など)は引けず false
- 引数の型は fns と同じ。戻り値は無い
- 差し替えで形が変わっても、BP と Rust でバインドした物は残る。events から消したイベントの分は外れる
- 書く場所は `fns` の後、`commands` の前

### インターフェース

```rust
uclass! {
    pub Lever : Actor;
    implements { "/Game/BPI_Usable"; }
    props { uses: i32 = 0; }
    fns {
        interact(by: Option<Actor>);
        can_use(by: Option<Actor>) -> bool;
    }
}

// 呼ぶ側。相手が何のクラスでも、実装していれば届く
if target.implements("/Game/BPI_Usable") {
    let ok = bp_fn!(target, "/Game/BPI_Usable", "CanUse", (Some(me)) -> bool).unwrap_or(false);
    bp_fn!(target, "/Game/BPI_Usable", "Interact", (Some(me)));
}
```

- クラスの行の次に `implements { "パス"; }` を書くと、そのインターフェースを実装したクラスになる。パスは BP のインターフェース(`/Game/BPI_Usable`)か、C++ の物(`/Script/モジュール.名前`)で、いくつでも並べられる。BP の Does Implement Interface が true になり、Message のノードとインターフェース型のピンからの呼び出しが届く
- インターフェースの関数と同じ名前の fns が、その実装になる(Interact は `interact`、CanUse は `can_use`)。引数は入力と同じ並びで書き、出力は戻り値に書く。型は Rust で受けられる型でよい(BP の byte は `i32`、Name・Text は `String`、クラスは `Option<Object>`)。Rust に運べない型の入力は書かずに飛ばす(出力が 2〜4 個なら、同じ順の組 `-> (i32, bool)`)
- 書かなかった関数は、呼ばれても何もせず、出力は 0 の値になる(BP で実装しなかったときと同じ)
- 出力が 5 つ以上の関数と、参照渡しの入力がある関数は、fns では実装にならない。引数の型や数が違う fns も同じ。LogMolt に `cannot implement ...` か `different parameters` が出て、その関数は書かなかった扱いになる
- fns の名前は UE の綴りに直して比べる(`can_use` → CanUse)。同じ綴りが無ければ、空白・`_`・大文字小文字だけが違う BP の関数を実装する(BP で「Can Use」と付けた関数も `can_use`)。ほかの記号が入った名前の関数は実装できない
- Rust から呼ぶのは、`bp_fn!` にインターフェースのパスを書く形。相手が実装していなければ何もせず、`None` か `false`。出力が 2 つ以上なら組で受ける(`-> (i32, bool)`)
- 実装しているかは `obj.implements("パス")`(BP の Does Implement Interface)
- パスが引けない・インターフェースでないときは、LogMolt に `implements ... cannot be used` が出て、そのインターフェースだけ付かない。文字で書いたパスなので、ほかから参照されていない BP のインターフェースはパッケージに入らない(Additional Asset Directories to Cook に入れる)
- C++ の側が `Cast<IFoo>(obj)` で仮想関数を直に呼ぶ作りだと届かない(BP が実装したときと同じ)。`IFoo::Execute_関数(obj)` で呼ぶ作りなら届く
- `implements` を足す・外すのは、クラスの形が変わる差し替えになる

### Subsystem とコマンド

```rust
uclass! {
    pub ArenaCheats : WorldSubsystem;
    props {}
    fns {
        add_score_cmd(args: Vec<String>);
    }
    commands {
        "sample.AddScore" => add_score_cmd;
    }
}
```

- 親に `GameInstanceSubsystem`・`WorldSubsystem`・`LocalPlayerSubsystem`・`EngineSubsystem` を書くと、UE の Subsystem になる
- 作られる時: GameInstance と LocalPlayer の物は遊び始め(PIE・ゲーム)。World の物はゲームと PIE の World ごとで、エディタの World には作らない。Engine の物は起動して wasm を読んだ後
- 実物は `molt::subsystem::<ArenaCheats>(self)` で引く。self の World の物が返り、無ければ None
- wasm を差し替えても、形が同じクラスは作り直さない(props もそのまま)。形が変わったクラスは古い物を外して新しい物を足す。古い物の `deinitialize` は呼ばれず、新しい物は `initialize` から始まる。遊んでいる途中の World なら `world_begin_play` も呼ばれる
- wasm から消したクラスの実物は、持ち主が終わるまで(PIE の終わり・エディタを閉じる)残り、何もしない
- `tick` は書いたクラスだけ回り、ゲームの一時停止の間は止まる

コマンド

- `commands` には、コンソールの名前と fns の関数を並べる。Subsystem の子にだけ書ける(ほかのクラスに書くと登録されず、LogMolt に Error)
- 関数の形は `fn(self, args: Vec<String>)`。打った名前の後ろの語が、空白で分かれて args に入る。違う形の関数を書くと Rust のコンパイルエラー
- 打つと、その World の実物が呼ばれる。エディタの Output Log の欄から打っても、PIE が動いていれば PIE の実物に届く。実物が無ければ LogMolt に `there is no ... here` が出て、何もしない
- 保存して差し替わると登録し直す。名前を変えたら前の名前は消える
- 別のクラスと同じ名前は、wasm が入らない(`two commands are named ...`)。C++ や BP が先に持つ名前は上書きせず、LogMolt に Error
- Shipping では登録しない
- 名前の頭には自分のプロジェクトの物を付ける(見本は `sample.`)

### 関数ライブラリ

状態を持たない関数は `ulibrary!` で書く。BP では対象なしの関数として出る(UE の関数ライブラリと同じ)

```rust
ulibrary! {
    pub Combat;
    fns {
        damage(base: i32, armor: i32) -> i32;
        spawn_hit_fx(world_context: Object, at: Vec3);
    }
}

impl Combat {
    fn damage(base: i32, armor: i32) -> i32 {
        (base - armor).max(1)
    }
    fn spawn_hit_fx(world_context: Object, at: Vec3) {
        let _ = spawn_class::<Actor>(world_context, "/Game/Fx/BP_HitFx", at);
    }
}
```

- 関数は `self` を取らない。props は書けない。続く値は Subsystem か Actor に置く
- 引数の名前を `world_context`(型は `Object` か `Option<Object>`)にすると UE の WorldContext になる。BP ではピンが隠れ、呼んだ BP が入る。spawn など World が要る関数に渡す
- Rust からはふつうの関数として `Combat::damage(10, 3)` で呼ぶ
- クラスの並び(`module!`)にも書く
- ゲームのスレッドの外(AnimBP のスレッドで動く関数など)からは呼べない。呼ばれると Rust に入らず 0 の値を返す

### レプリケーションと RPC

```rust
uclass! {
    pub Ship : Pawn, replicated;
    props {
        hp: i32 = 100 => replicated(notify = on_hp);
        ammo: i32 = 30 => replicated(owner_only);
    }
    fns {
        on_hp(old: i32);
        press_fire();
        server fire(dir: Vec3) => validate(can_fire);
        multicast unreliable spark(at: Vec3);
        client you_died();
    }
}

impl Ship {
    fn on_hp(self, old: i32) { /* ... */ }
    fn press_fire(self) { molt::rpc!(self.fire(Vec3::new(1.0, 0.0, 0.0))); }
    fn can_fire(self, dir: Vec3) -> bool { dir.length() <= 1.0 }
    fn fire(self, dir: Vec3) { /* ... */ }
    fn spark(self, at: Vec3) { /* ... */ }
    fn you_died(self) { /* ... */ }
}
```

- クラスの行の `replicated` で、Actor・ActorComponent は既定で送る物(Replicates)になる。Actor は、足した Object を送る一覧(bReplicateUsingRegisteredSubObjectList)も使う
- props の `=> replicated` でサーバーから送る。`replicated(条件)` の条件は `none`・`initial_only`・`owner_only`・`skip_owner`・`simulated_only`・`autonomous_only`・`simulated_or_physics`・`initial_or_owner`・`replay_or_owner`・`replay_only`・`skip_replay`・`never`
- `notify = 関数` は、届いた値が変わったときに受けた側で呼ぶ。fns に `on_hp()` か、前の値を受ける `on_hp(old: i32)` で書く。サーバーで自分が入れた値では呼ばれない
- fns の頭に `server`・`client`・`multicast` を付けると RPC。既定は届くまで送り直す(Reliable)。`unreliable` を足すと送り直さない。RPC は値を返せない
- Rust から送るのは `molt::rpc!(self.fire(dir))`、ほかの型の物や impl の外からは `molt::rpc!(Ship::fire(ship, dir))`。`self.fire(dir)` と直に呼ぶと、送らずにその場で動く。BP から呼んだときは送られる
- `=> validate(関数)` は、受けたサーバーで本体の前に呼ぶ。false なら本体を呼ばず、送ってきたクライアントを切る
- server の RPC を送れるのは、そのクライアントが持ち主の物(自分の Pawn・PlayerController・set_owner した物)だけ。UE の決まり
- 親を `Object` と書いて `replicated` を付けたクラスは、持ち主の Actor・ActorComponent に乗って送られる。サーバーで `new_object::<T>(owner)` で作り、`molt::add_replicated_sub_object(owner, obj)` で足す。RPC は持ち主の接続を通る
- Push Model を入れたプロジェクトでも、props の `set` は変わったことを UE に知らせる
- PIE で何人かを 1 つのエディタで動かすと、2 人目からは Rust の static が別になる(パッケージ版と同じく、サーバーとクライアントで混ざらない)。行で止められるのは 1 人目だけ
- ネットで遊んでいる PIE の間は、クラスの形を変える保存は PIE の終わりまで待つ(右下に出る)。関数の中身だけの変更はすぐ入る

### 一覧から選ぶ props

詳細パネルで、文字列の props を一覧から選ばせる(UE の GetOptions)

```rust
molt::options_enum! { pub enum Mode { Easy, Normal, Hard } }

uclass! {
    pub Stage : Actor;
    props {
        mode: Mode = Mode::Normal => options(mode_names);   // Rust の enum で持つ
        map: String = "Forest".to_string() => options(map_names);   // 文字列のまま持つ
    }
    fns {
        mode_names() -> Vec<String>;
        map_names() -> Vec<String>;
    }
}

impl Stage {
    fn mode_names(self) -> Vec<String> { Mode::names() }
    fn map_names(self) -> Vec<String> { vec!["Forest".into(), "Cave".into()] }
}
```

- `=> options(関数)` は String の props と `options_enum!` の型に付けられる。関数は fns に `名前() -> Vec<String>;` で書く
- 一覧は詳細パネルが開くたびに関数を呼んで作る。一覧の中身を変えても、形の変更にはならない
- 値は名前の文字列で保存される。BP からも文字列に見える(Switch on String で分けられる)
- `options_enum!` の型は、Rust では `self.mode().get()` が enum で返る。一覧に無い名前(消した項目など)は最初の項目として読む
- 関数が無い・形が違うときは一覧が出ず、LogMolt に `options of prop ...` が出る

### DataAsset

`PrimaryDataAsset` を親にすると、props がそのまま Data Asset の項目になる。コンテンツブラウザーの Data Asset の作成で、クラスに選ぶ

```rust
uclass! {
    pub ItemData : PrimaryDataAsset;
    props {
        power: i32 = 5;
        speed: f32 = 1.5;
    }
    fns {}
}
```

- 読むときは `molt::load::<ItemData>("/Game/Items/DA_Sword")` で、`item.power().get()` の形
- 親は `PrimaryDataAsset`。`DataAsset` は BP で継げないので親にできない
- 自作の C++ のクラスの初期値から、Rust のクラスの Data Asset をハード参照で指さない。ソフト参照(`TSoftObjectPtr`)にする。パッケージ版では Rust のクラスはエンジンの準備の途中でできるので、起動の最初の読み込みで読まれる物には間に合わない。BP・マップ・ゲーム中の `load`・Asset Manager から指す分は間に合う

### ドラッグとドロップの仕様

![ドラッグ&ドロップの状態](figures/state-dragdrop.svg)

図の「見本」は UI Playground での動き

| 起きたこと | 呼ばれる関数 | UE 側 |
|---|---|---|
| 左ボタンで押して少し動かした | 運ぶ側の `drag_start` | true なら、操作とカーソルの写しができる。false なら何も始まらない |
| `drop` を持つ部品の上で放し、true が返った(受理) | 受ける側の `drop` | 終わる。`drag_cancelled` は呼ばれない |
| `drop` が false を返した(拒否) | 受ける側の `drop`、続けて運ぶ側の `drag_cancelled` | 終わる |
| 枠の外で放した・Esc・`drop` を持たない所で放した(キャンセル) | 運ぶ側の `drag_cancelled` | 終わる |

- 運ぶ側も受ける側も、Rust の UserWidget であること
- 始まるのは左ボタンだけ。押した位置は Rust に渡らない
- 受ける側は、放した所のいちばん手前の部品から決まる。`drop` を持たない部品は親の部品へ回り、どこも受け入れなければキャンセル
- 無い物: ドラッグ中に受ける側へ入った・出たを知らせるイベント、カーソルに付く見た目を替える口、位置の基準を選ぶ口

### 入力

- `key_down(ctx, "W")` で、キーが今押されているかを見る。tick の中で毎フレーム見る。名前は UE のキーの名前(`"SpaceBar"`・`"Left"`・`"Escape"` など)
- `key_pressed(ctx, "F")` は、押された瞬間の 1 回だけ true。tick の中で毎フレーム聞く。マウスのボタンも同じ(`"LeftMouseButton"`)
- `key_pressed` は「聞いた物(ctx)とキー」の組ごとに覚える。別の物が同じキーを聞いても取り合わない。同じ物が 1 フレームに 2 回聞くと、2 回目は false
- `key_pressed` を初めて聞いた回は、押されていても false。ホットリロードの直後も同じで、押しっぱなしのキーを「今押した」と読まない
- 押された瞬間をイベントで受ける口は無い
- UserWidget のキー・マウスの移動・ホバーのイベントと、入力のアクションにバインドする口は無い
- UserWidget でキーを受けたいときは、WBP のグラフで受けて Rust の fns をノードで呼ぶか、tick で `key_down` を見る
- ドラッグ中の Esc は別で、UE がドラッグをやめさせ、`drag_cancelled` が呼ばれる

### セーブ

`SaveGame` を親にしたクラスの props が、そのままセーブファイルに残る

```rust
// 書く(ArenaSave は SaveGame を親にした uclass!)
if let Some(save) = class_of::<ArenaSave>().and_then(GameplayStatics::create_save_game_object).and_then(|s| s.cast::<ArenaSave>()) {
    save.best().set(12);
    GameplayStatics::save_game_to_slot(save, "ShapeRush", 0);
}
// 読む
let best = GameplayStatics::load_game_from_slot("ShapeRush", 0).and_then(|s| s.cast::<ArenaSave>()).map(|s| s.best().get());
```

保存先は [エディタと配布版の違い](#エディタと配布版の違い)

### async とログと計測

```rust
spawn_task(*self, async move {
    delay(1.0).await;
    self.restart();
});
```

- `spawn_task(持ち主, async ...)`、`delay(秒).await`、`delay_real(秒).await`、`next_frame().await`。取り消す口は無く、持ち主が消えた処理は捨てられる
- 差し替えと、Rust が止まった後の作り直しで全部消える(消えた数が Warning で出る)。その後に `begin_play` は呼び直されないので、消えると困る処理は、きっかけ(イベントやタイマー)のたびに始める
- `delay` はゲームの時間で待つ。`set_timer` と同じく、一時停止の間は止まり、Global Time Dilation に従う。レベルを移っても残りの秒だけ待つ
- `delay_real` は本当の時間で待つ。一時停止の間も進むので、ポーズ画面の演出に使う
- `next_frame` は一時停止の間も進む
- 持ち主がゲームのワールドに居ないとき(EngineSubsystem、編集中のレベル)は、`delay` も本当の時間で待つ

BP の Timeline と、時計の印が付くノード(Latent)に当たる物

```rust
spawn_task(*self, async move {
    // 0.5 秒かけて、t が 0.0 から 1.0 へ進む。終わると続きが走る
    timeline(0.5, |t| door.set_rotation(Rot::new(0.0, 90.0 * t, 0.0))).await;
    // UE の Latent の関数を呼び、終わるまで待つ。info は latent_info の引数へそのまま渡す
    latent(|info| KismetSystemLibrary::delay(*self, 0.3, info)).await;
});
```

- `timeline(秒, |t| ...)` は、毎フレーム `t`(0.0 から 1.0)を渡す。最初は待たずに 0.0 で 1 回、最後はちょうど 1.0 で 1 回呼び、そのフレームに続きへ進む。秒数が 0 以下か NaN なら、1.0 で 1 回だけ呼ぶ
- 時計は `delay` と同じ(一時停止で止まり、Global Time Dilation に従う)。`timeline_real` は本当の時間で進む
- カーブを使うときは、`t` をカーブに通す。キーの並びを書いて `curve_value(&キー, 時刻)` で値を出すか、カーブのアセットを読んで `CurveFloat` の `get_float_value` を使う。`curve_value` は UE のカーブと同じ式で、つなぎ方は `CurveInterp::Linear`・`Constant`・`Cubic`(傾きつき)。重み付きの傾きは扱わない
- BP の Timeline の Play と Reverse(途中から折り返す動き)は、今の割合を props に持って書く。新しい動きを始めるたびに番号を進め、古い `timeline` の中では番号が違えば何もしない
- BP の Timeline をそのままの進み方で動かす口が `play_timeline(forward, 長さ, ループするか, || 今の位置, |old, new, events, update| ...)`。位置(秒)を毎フレーム動かし、動くたびに後ろの関数を呼ぶ。`events` が true ならイベントを鳴らす所、`update` が true なら Update を鳴らす所で、false を返すと止まる。ループしない Timeline が端まで行くと true で明ける。ループするときは、端を越えたフレームに端まで進めてから反対の端へ飛び、越えた分だけ進む。`timeline_crossed(old, new, forward, 長さ, 鍵の時刻)` は、その動きがイベントの鍵をまたいだかを返す(境目は UE と同じ)。`molt.BpToRust` が Timeline のノードを書くのに使う
- アセットやクラスを裏で読むのが `load_async::<T>(パス).await`(BP の Async Load Asset)。読み終わるまで待ち、読んだ物を `Option<T>` で返す。無いパス・空の文字は None で、ログに Error は出ない。もうメモリにある物でも、明けるのは早くて次のフレーム

```rust
const TRACK: [CurveKey; 2] = [CurveKey::new(0.0, 0.0, CurveInterp::Cubic, 0.0, 7.3), CurveKey::new(0.3, 1.0, CurveInterp::Linear, 0.0, 0.0)];

// to は 1.0(Play)か 0.0(Reverse)。alpha と run は props
fn run_door(self, to: f64) {
    let run = self.run().get() + 1;
    self.run().set(run);
    let from = self.alpha().get();
    spawn_task(self, async move {
        timeline(0.3 * (to - from).abs(), |t| {
            if self.run().get() != run { return; }
            let alpha = from + (to - from) * t;
            self.alpha().set(alpha);
            self.move_door(curve_value(&TRACK, alpha * 0.3));
        }).await;
    });
}
```

- `timeline` が動き出すのは、BP の Timeline より 2 フレームほど後(`spawn_task` の処理は次のフレームから進み、最初の 1 回は 0.0 を渡す)。通る曲線と止まる場所は同じ
- `latent(|info| ...)` は、`ue.rs` の関数のうち `latent_info` の引数を持つ物(`delay`・`move_component_to`・`load_stream_level` など)に使う。関数は `latent(...)` を書いた所ですぐ呼ばれ、`await` は終わりを待つ。同時にいくつでも待てる
- `await` の値は bool。最後まで終わったら true。関数が処理を始めなかったとき(ワールドが取れない物を渡した、など)は、待たずに false で明ける
- レベルを移っても、待ちは続く(UE は Latent の処理を GameInstance に持たせている)。続きが走るのは、`spawn_task` の持ち主が残っているとき
- ゲームの一時停止の間は明けない(UE が Latent の処理を進めない)。再開すると明ける
- `latent` は呼ぶたびに別の待ちになる。`retriggerable_delay` を呼び直しても前の待ちは延びないので、延ばしたい待ちは `set_timer` を掛け直して書く
- どちらも途中の状態は wasm のメモリにあり、差し替えで消える(`delay` と同じ)。続きが要る物は、行き先の値を props に置いて掛け直す

| マクロ | すること |
|---|---|
| `log!` / `warn!` / `error!` | LogMolt へ 1 行。書いた場所(ファイル:行)が付く |
| `watch!(物, "名前", 値)` | 画面の決まった行に出し続ける。呼ぶのをやめると灰色で 5 秒残ってから消える。遊びを止めている間は消えない |
| `watch!(式)` | 同じ。名前は式の文字と書いた場所(ファイル:行)になる |
| `changed!(物, "名前", 値)` | 値が変わったときだけログへ出す |
| `trace!(式)` | 「式 = 値」をログへ出し、値をそのまま返す |

計測は、コンソールで `molt.Profile 1`(やめるのは `0`)。関数ごとに「Rust の中の時間」と「Rust から呼んだ UE の関数の時間」が出る。パッケージ版では、直に呼ぶ形でビルドされた呼び出し(専用の口・`location()`・props の読み書きなど)の時間は「Rust の中の時間」の側に入る。`molt.Profile dump` で、表をログと `Saved/Profiling/Molt` の CSV に書く。起動の引数 `-MltProfile` なら、終了時に表を書く(パッケージ版でも同じ。Shipping の CSV は `%LOCALAPPDATA%\<プロジェクト名>\Saved\Profiling\Molt`)。関数の中を分けて計るときは `molt::scope!("名前");`(何万回も回る内側のループには書かない)

### 数の多い物を動かす

Rust の中の計算は C++ と大きくは変わらない。時間がかかるのは UE と Rust の行き来で、tick を持つ物を 1 体置くごとに、毎フレームの行き来が 1 回増える。同じ動きの物(群れ・弾・敵の AI)が多いときは、1 体ずつに tick を書かず、管理役の 1 つ(GameMode・WorldSubsystem・管理用のアクター)の tick で全員を回す

```rust
uclass! {
    pub Swarm : WorldSubsystem;
    props {
        ants: Vec<Actor> = Vec::new();
    }
    fns { tick(dt: f32); }
}

impl Swarm {
    fn tick(self, dt: f32) {
        let ants = self.ants().get();
        let moved: Vec<Vec3> = molt::locations(&ants).into_iter().map(|at| at + Vec3::new(100.0 * dt as f64, 0.0, 0.0)).collect();
        molt::set_locations(&ants, &moved);
    }
}
```

- `molt::locations(&物の並び)` は全員の場所を 1 回で読む。消えた物は `Vec3::ZERO`
- `molt::set_locations(&物の並び, &場所の並び)` は 1 回で書く。短い方の数だけ動かし、消えた物は飛ばす。戻り値は動かした数。動かし方は `set_location` と同じ(当たりで止まらない)
- 1 体ずつ `location()`・`set_location()` を呼んでも、tick を 1 か所にまとめるだけで大きく速くなる。まとめ読み書きはその上の一押し
- 動かす物は tick を書かない(`tick` が fns に無いクラスは UE の Tick に載らない)
- 見本は Shape Rush の `ArenaMode::move_chasers`
- 経路探索や近い物の検索のように、1 フレームに重い計算を何万回もする物は、C++ で UE のスレッド(`ParallelFor` など)を使って書き、[専用の口](#c-の関数を直に呼ぶ)か UFUNCTION にして、フレームに 1 回、並びごと渡して呼ぶ。Rust はゲームスレッドの 1 本でしか動かない
- SIMD 命令(`target-feature=+simd128`)は付けない。パッケージ版の変換(wasm2c)が SIMD の wasm をビルドできない

### テストを書く

テストは「こうしたら、こうなるはず」をコードで書き残した物。`Molt` フォルダーで `cargo test` を流すと、UE を起動せずに全部を確かめ直せる。確かめるのは Rust に書いたルール(計算・判定・値の変わり方)で、UE の代わりは偽のホスト `molt::mock` がする

[最初のクラス](#最初のクラス) の `Spinner` なら、同じファイルの下にこう書く

```rust
#[cfg(test)]
mod tests {
    use super::*;
    use molt::{mock, Handle, Value};

    const SET_ROTATION: &str = "/Script/Engine.Actor::K2_SetActorRotation";

    // tick 1 回で、speed × dt だけ回る
    #[test]
    fn tick_turns_by_speed_times_dt() {
        // 用意: 偽の世界を空にして、Spinner を 1 つ置く
        mock::reset();
        let spinner = Spinner::from_raw(mock::spawn_of("Spinner"));
        spinner.speed().set(90.0);
        // 動かす
        spinner.tick(0.5);
        // 確かめる: UE に渡した回転は 45 度
        let call = mock::calls().into_iter().find(|call| call.0 == SET_ROTATION).unwrap();
        assert_eq!(Rot::read(&call.2), Rot::new(0.0, 45.0, 0.0));
    }
}
```

- 形は「用意 → 動かす → 確かめる」。`assert!`・`assert_eq!` が外れると、そのテストの名前と外れた行が出る
- テストの頭に、守る約束を 1 行のコメントで書く。書くのは、破られると困るのに気づきにくい約束。見ればわかる事(初期値がそのまま入る、など)は書かなくてよい
- `#[cfg(test)]` の中は wasm に入らない
- 流し方は `cargo test`(全部)、`cargo test -p game`(クレート 1 つ)、`cargo test tick_turns`(名前に含む物だけ)
- molt ごとコンパイルするので、`ue.rs` が変わった直後は 1〜2 分かかる。UE に触らないルール(計算・判定・面のデータ)は、molt に頼らない別のクレートに分けて `cargo test -p 名前` で流すと、待たずに済む
- 長い見本は `sample/src/arena.rs`(Shape Rush)と `sample/src/playground.rs`(UI Playground)の一番下

| `molt::mock` の道具 | すること |
|---|---|
| `mock::reset()` | 偽の世界を空にする。テストの最初に呼ぶ |
| `mock::spawn()`・`mock::spawn_of("型の名前")` | 物を 1 つ作ってハンドルを返す。`Spinner::from_raw(ハンドル)` で型を付ける。`cast::<T>()` を通す物は `spawn_of` で作る |
| `mock::destroy(ハンドル)` | 物を消す。以後 `is_valid()` は false |
| `mock::set_time(秒)` | 時計を合わせる。`delay` の続きは、合わせた後に `molt::task::poll_tasks()` を呼ぶと進む |
| `mock::set_paused(true)` | ゲームを一時停止した事にする。その間は `set_time` で `delay_real` だけが進む |
| `mock::set_key("W", true)` | キーを押した・離した事にする |
| `mock::set_return("クラスのパス::関数名", &[マス])` | UE の関数が返す値を決める。決めていない関数は 0 を返す |
| `mock::calls()` | 呼んだ UE の関数の記録(クラスのパス::関数名、相手、引数のマス)。引数は `型::read(&マス)` で読む |
| `mock::logs()`・`watches()`・`timers()`・`binds()` | 出したログ、`watch!` の値、掛けたタイマー、バインドしたデリゲートの記録 |
| `mock::alive_of("クラス")` | その名前で作られて、まだ生きている物 |

偽の世界は、物・場所・props・呼んだ関数の記録だけを持つ

| 物 | 偽の世界では |
|---|---|
| props | 読み書きできる。`uclass!` に書いた初期値は入らず、0 や空から始まる。要る値はテストで入れる |
| 場所(`location`・`set_location`) | 読み書きできる |
| UE の関数 | 記録するだけで何も起きない。戻り値は `set_return` の値か 0。`K2_DestroyActor` は本当に消し、`new_object` は本当に作る |
| `spawn`・`add_component`・`load`・ウィジェット | ハンドルができる。中身(メッシュや見た目)は無い |
| `begin_play`・`tick`・イベント | 自動では呼ばれない。テストから関数を直に呼ぶ(`runner.on_touch(...)`) |
| タイマー・デリゲート | 記録だけ。時間が来ても呼ばれない |
| `latent` | 待ちが記録されるだけ。`mock::finish_latent()` を呼ぶと、待っている物が全部終わった事になる(true で明ける)。`mock::drop_latent()` は、処理が始まらなかった事にする(false で明ける) |
| 当たり判定・物理・BP・Subsystem・ネット | 無い。UE が返すはずの答えは `set_return` で決める |

### UE の中でテストを流す

`cargo test` の偽の世界には、tick も当たり判定も無い。本物の UE でしか確かめられない約束(tick で動く、トレースが壁に当たる、タイマーが鳴る、`uclass!` の初期値が入る)は、UE の中で流すテストに書く

[最初のクラス](#最初のクラス) の `Spinner` なら、同じファイルにこう書く

```rust
// editor_only! と、with_classes! の #[cfg(debug_assertions)] で、パッケージには入らない
molt::editor_only! {
    use molt::{spawn, UeTest, Vec3};

    uclass! {
        pub SpinnerChecks : UeTest;
        props {}
        fns {
            spinner_turns_in_a_real_tick();
        }
    }

    impl SpinnerChecks {
        // 本物の tick 1 回で、speed × dt だけ回る
        fn spinner_turns_in_a_real_tick(self) {
            // 用意: 自分と同じワールドに Spinner を置く(speed は初期値の 90)
            let spinner = spawn::<Spinner>(*self, Vec3::ZERO).expect("spinner");
            // 動かす: ワールドを 0.1 秒ぶん、1 フレーム進める
            self.step(0.1);
            // 確かめる: 9 度回っている
            let yaw = spinner.get_actor_rotation().yaw;
            assert!((yaw - 9.0).abs() < 0.01, "yaw is {yaw}");
        }
    }
}

sample::with_classes!(Spinner, #[cfg(debug_assertions)] SpinnerChecks);
```

- 親を `UeTest` にしたクラスの、引数も戻り値も無い fns が 1 本ずつテストになる
- 1 本ごとに空のワールドが作られ、そのクラスの実物が 1 つ置かれて、関数が 1 回呼ばれる。終わるとワールドごと捨てるので、前のテストの物は残らない
- `spawn` の ctx には `*self` を渡す。自分と同じワールドに置かれる
- `self.step(秒)` でワールドが 1 フレーム進む。置いた物の `tick`・タイマー・物理・重なりのイベントは、ここで動く
- `assert!` が外れると、そのテストは失敗になり、外れた行とメッセージが結果に出る。`molt::error!` のログが出たテストも失敗になる。1 本が失敗しても、次のテストは流れる
- 流すのはエディタで、PIE の外。コンソールに `molt.Test.Run`(全部)、`molt.Test.Run SpinnerChecks`(クラス 1 つ)、`molt.Test.Run SpinnerChecks.spinner_turns_in_a_real_tick`(1 本)。Session Frontend の Automation にも `Molt.Rust` の下に並ぶ
- 画面なしで流すなら `UnrealEditor-Cmd.exe <プロジェクト>.uproject -ExecCmds="Automation RunTests Molt.Rust; Quit" -nullrhi -unattended -nosplash`。失敗があると、終了コードが 0 以外になる
- テストのクラスを `molt::editor_only! { }` で包み、クラスの並びに `#[cfg(debug_assertions)]` を付けると、パッケージには入らない。`molt::module!` を使っているときも、同じように並べる
- 長い見本は `sample/src/arena.rs` の `ArenaChecks`

| 物 | UE の中のテストでは |
|---|---|
| props | `uclass!` に書いた初期値が入っている |
| `begin_play` | 置いたときに呼ばれる |
| `tick`・物理・重なり | `step` で進む。1 回の `step` は 1 フレーム。長さは World Settings の Max Undilated Frame Time(既定 0.4 秒)までで、超えると Warning が出て、その長さだけ進む。長く進めるときは `step` を何回か呼ぶ |
| タイマー | `step` で進む。数え始めるのは、掛けた次の `step` の終わりから。0.5 秒のタイマーなら、`step` を 1 回はさんでから 0.5 秒ぶん進める |
| `delay`・`delay_real`・`next_frame` の続き | 進まない(エンジンのフレームの頭で進むため)。待ちの先を確かめるときは、続きの中身を関数に分けて直に呼ぶ |
| GameInstance | 無い(空のワールド)。GameInstance の Subsystem に頼る所は、PIE で確かめる |

### 行で止める

| 操作 | すること |
|---|---|
| `molt.Break playground.rs:259` | その行で止める。パスは後ろだけでよい。コードの無い行なら、10 行先までの最初のコードのある行に置く |
| `molt.Break game/src/lib.rs:32` | `lib.rs` はクレートごとにある(game・sample・molt)。名前だけで複数に当たれば、wasm にするパッケージ(既定は game)の方に置き、ほかの候補をログに出す。ほかのクレートに置くときは `sample/src/lib.rs:32` のようにフォルダーから書く |
| `molt.Break` | 置いた行と、置けたかどうかを出す |
| `molt.Break.Clear [ファイル:行]` | 外す。何も書かなければ全部。置いた行は人ごとの設定に残り、次の起動でも置かれる(外すまで) |
| Continue(F5)・ツールバーの Resume・Skip | 続ける。次に置いた行に来るまで流す |
| Step Over(F10) | 次の行で止める。呼んだ関数の中では止めない |
| Step Into(F11) | 次の行で止める。呼んだ関数の中でも止める(標準ライブラリ・依存・molt の中は飛ばす) |
| Step Out(Shift+F11) | 今の関数を抜けて、呼んだ側で止める |
| ツールバーの Stop、PIE の窓の Esc・窓を閉じる | 続きは止めずに流して、PIE を終える |

- 止まるのは PIE の中だけ。止まると PIE が一時停止になり、出力ログと右下の通知に行が出る。通知の行を押すと、その .rs を IDE で開く
- 止まるとタブ「Rust Debugger」が開く(止めていなくても、ウィンドウ → Developer Tools → Debug から開ける)。左上が呼び出しの並び(選ぶとその段の変数、ダブルクリックで .rs を開く。標準ライブラリ・依存・molt の段は [external code] に 1 行でまとまる)、左下が置いた行の一覧(置けなかった行は警告の色で、理由は行に重ねて出る。× で外す。上の欄に `ファイル:行` を打って Enter で足す)、右が変数の木(名前・値・型)。出力ログにも並びと変数が出る
- 値の出方: String と &str は "文字"、Vec と &[T] は [長さ] と要素(先頭 64 個)、Option・Result・enum は Some(5)・None、組は (3, 2.5)、UE の物(Actor・UserWidget・uclass! のクラス)は物の名前で、開くと Rust と BP で足したプロパティ
- 呼んだ側の段では、wasm のローカルに置かれた変数は読めない(線形メモリにある物だけ出る)。読めない値は理由を <> で出す
- ステップの途中で Rust の呼び出しが終わったら、ステップをやめて流す(次のフレームの別の処理では止まらない)
- 止めている間は、ほかの Rust の呼び出し(UMG の部品・タイマーなど)は呼ばれずに飛ばされる
- UMG の部品の Tick・OnPaint から来た行では止まらない(1 回だけ Warning が出る)。入力・タイマー・アクターの Tick・BeginPlay から来た行では止まる
- 実物の置き直しの最中(形を変えた差し替え、BP のコンパイル)に来た行では止まらない。置き直しは新しい実物の `begin_play` を呼び直すので、そこに置いた行はこのときだけ素通りする
- 止めている間は、PIE をその場で終える操作(レベルを開く・新規レベル・レイアウトの読み込み)は行われない。確認の窓は出ず、右下の通知に出る。Continue か Stop の後でやり直す
- 置けないときは「置いた」と出さず、理由が出る。エディタが全員で使う wasm のまま(行の表を外してある。このエディタでビルドすると置ける)、.rs を wasm のビルドの後に保存した、そのファイルが wasm に無い、など。wasm が差し替わるたびに置き直す
- 行の表と変数の情報は `Cargo.toml` の `[profile.dev]` の `debug = "full"`・`opt-level = 0` が作る。ここを変えると置けない・変数がほとんど読めない。molt(`opt-level = 3`・`debug = false`)の中には置けない
- 無い物: 値の書き換え、式の評価、条件付きの止め。HashMap などの中身は構造体のまま出る

### ホットリロード

1. `Molt` フォルダーの `.rs` か `Cargo.toml` を保存する。エディタに触らなくても、PIE 中でも始まる
2. cargo が走り、通ると次のフレームの頭で wasm が差し替わる
3. 差し替えが通った wasm だけが `Molt/game.wasm` へ写され、出力ログに `LogMolt: reloaded: total ... ms`、右下に通知が出る

保存を待たずに流すときは、コンソールで `molt.Build`。エディタの起動時にも 1 回ビルドする

クラスの親・props・widgets・fns(形)が変わったとき

- 形が変わったクラスだけ作り直し、実物(レベルに置いた物・PIE 中の物・BP の子)を新しいクラスへ置き直す。ログに `reinstanced N class(es)` が出る
- props の値は残る。足した props は初期値になる
- 遊んでいる途中(PIE)の実物は、置き直しのときに `begin_play` がもう一度呼ばれる(UE が、置き直した実物の BeginPlay を呼ぶ)。`begin_play` で物を置く・部品を足すクラスは、props に覚えた相手がもう居れば何もせず戻る形にする。そうしないと同じ物が 2 つになる
- タイマーとデリゲートは新しい物へ移る。fns から消えた関数の分は外れ、Warning が 1 行出る
- wasm から消えたクラスの実物は残るが、何もしなくなる(Warning が出る)

| 変える物 | エディタを開いたまま |
|---|---|
| 関数の中身、props(構造体・配列・マップ・一覧から選ぶ型も)、fns、events、`ulibrary!` の関数、クラスを足す・消す、親を変える | できる |
| C++ の側(`MLT_HOST` の受け口、自作の UCLASS) | C++ のビルドが要る |
| 構造体・UENUM を Rust で作る | 無い([未対応](#未対応)) |

| 起きたこと | どうなるか |
|---|---|
| cargo が通らない | 何も差し替わらず、前の動きのまま。エラーは LogMolt の `cargo:` の行と右下の通知 |
| 来た wasm が読めない・版が違う | 入れずに、前の wasm が動き続ける |
| panic、範囲外の読み書き、長すぎる呼び出し | wasm の中で止まる。UE は落ちない。そのフレームの残りに来た呼び出しは捨てられ、次のフレームから続く。止まる前に書いた props は残る |

`Molt` フォルダーの直下に `.molt-hold` という名前のファイルがある間は、保存しても自動ビルドしない。消すと、その間に保存があったときだけ 1 回ビルドする。続けて何ファイルも書き換える間(AI に書かせるときなど)に使う

エディタを開かずにゲームだけを起こす `-game`(`UnrealEditor.exe <.uproject> -game`)でも、保存の見張り・ビルド・差し替え・`Molt/game.wasm` への写しが動く。エディタとの違いは次のとおり

| 項目 | エディタ | `-game` |
|---|---|---|
| 起動時のビルド | 起動を待たせず、終わったら差し替える | Rust のクラスを作る前に、終わるまで待つ。最初のフレームから今のソースで動く。ログに `loaded at startup (cargo ... ms, built before the classes were created)`。変わっていなければ `startup build: the shared wasm is up to date` |
| 形が変わる保存 | 実物を置き直して差し替える | 差し替えない。ログに `the shape of a Rust class changed ... Restart to run it`、画面の左上に同じ知らせ。次の起動で入る |
| 知らせ | 右下の通知とステータスバー | LogMolt と、画面の左上の文字 |
| `ue_project` の書き直し、`molt.GenBindings`、行で止める | ある | 無い |

- 起動時のビルドが通らないときは、`Molt/game.wasm`(書き換える前のコード)で起動する。ログに `the startup build failed. The shared wasm runs`、画面の左上にも出る
- 起動時のビルドの間は、画面が出るのが cargo の時間だけ遅れる(変わっていなければ 1 秒未満)。環境設定の Build On Startup を切ると待たない
- エディタと `-game`、`-game` どうしを同時に動かしてよい。`Molt/game.wasm` へ写す前に、cargo の出力が後から作り直されていないかを見て、作り直されていれば写さず、形の控えも書かない(ログに `the shared wasm was not written: another build finished after this one`)。新しくビルドした側が写す
- 出荷用の wasm は、`-game` でも裏で追いかける。始まるのは 15 秒後で、終わる前に閉じると止まる。続きは、次に起こした UE(エディタか `-game`)が起動時に見て作る
- 形が変わる保存をした後、起こし直すまでの間は、`Molt/game.wasm` は保存の前のソースの物のまま。その間に出荷用の wasm が裏で作られると、そちらだけ新しいソースの物になる。コミットは、起こし直して `loaded at startup` が出た後にする

### スクリプトや AI から動かす

エディタの画面を見ずに「書き換える → 待つ → 結果を読む」を回すための口。ファイルはプロジェクトの `Saved/Molt` に書く

| 口 | 中身 |
|---|---|
| `LastReload.json` | ビルドと差し替えのたびに書く。`seq` が進み、`result` が `building` から `reloaded`・`build_failed`・`apply_failed`・`tool_missing` に変わったら 1 回分が終わり。`diagnostics` に cargo のエラーと警告(`location` はファイル:行:列)、`reinstanced` に置き直したクラス |
| `molt.Dump` | `State.json` に、Rust のクラス(親・親の種類・fns・props・events・options)と、それを継いだ BP(コンパイルの状態)を書く |
| `molt.Props [語 ...]` | `Props.json` に、今ある Rust の実物(Rust のクラスとそれを継いだ BP)と props の今の値を、World ごとに書く。PIE のサーバーとクライアントは別の World として並ぶ(`kind`・`net_mode`・`pie_instance`)。語を付けると、名前・ラベル・クラス・Rust の型名にどれかを含む物だけ。アクターは `location` も。1 回に 2000 個まで(超えたら `truncated`) |
| `molt.BpCompare <BP のパス> <Rust の型名> [秒] [イベント ...]` | PIE 中に、BP とそれを書き直した Rust のクラスを動かして比べ、`BpCompare.json` に書く([Blueprint を Rust に書き直す](#blueprint-を-rust-に書き直す)) |
| `molt.BpToRust <BP のパスかフォルダー>` | BP を Rust にして `BpToRust/<BP の名前>.rs` に書く。書けた関数は本体まで、書けない関数は手順のコメントつきの `todo!()`([Blueprint を Rust に書き直す](#blueprint-を-rust-に書き直す))。エディタを開かないときは `-run=MLT_BpToRust -Blueprint=<パス>` |
| `molt.Test.PIEStart`・`molt.Test.PIEEnd` | PIE を新しい窓で始める・終える。ログに `molt.Test: PIE started` / `ended` |
| `molt.Test.Compile <BP のパス>` | BP をコンパイルし直す。ログに `molt.Test: compiled <パス> status=<状態>` |
| `molt.Test.Options <置いた物の名前> <props の UE の名前>` | 詳細パネルが出す一覧を、同じ作り方で作ってログに出す。`molt.Test: options <名前> = a,b,c` |

### Blueprint を Rust に書き直す

コンソールで `molt.BpToRust /Game/Folder/BP_Name`(フォルダーを渡すと、中の BP を全部)。プロジェクトの `Saved/Molt/BpToRust/<BP の名前>.rs` に、その BP を Rust にした物ができる。ワークスペースの外なので、書いてもビルドは始まらない。使うときは `game/src` に写し、`lib.rs` に `mod` を足し、クラスを `module!` に並べる

出力の中身

| 部分 | どう作られるか |
|---|---|
| `uclass!` の親・props・fns・events | BP から機械で写す。props は変数の名前・型・初期値とコンポーネント、fns はイベントと関数の形、events はイベントディスパッチャー |
| 関数の中身 | 中のノードが全部書けるときは、Rust の本体が書かれる。書けないノードが 1 つでもあれば `todo!()` になり、止まった理由(`not written by machine:`)とグラフの手順がコメントに残る |
| コンポーネントの木 | `build_components` という関数になる。BP で変えてある設定(メッシュ・当たりの設定・場所など)ごと `add_component_with` で足す |
| 関数ライブラリの BP | `ulibrary!` になる。関数は `self` を取らず、頭の引数が `world_context`(BP の隠れた WorldContext)。自分の関数の呼び出しは `Self::名前(world_context, ...)` |
| コンストラクションスクリプト | `construction_script` という関数になる |
| `begin_play` の先頭 | `build_components`、コンポーネントのイベントのバインド、`construction_script` の順に呼ぶ行が入る。BP に BeginPlay が無ければ `begin_play` が足される |
| Timeline | トラックのキーが `const`、今の時間が props になり、`名前_play(forward, restart)`・`名前_stop()`・`名前_set_new_time(time)`・`名前_update(time)`・`名前_finished()` の関数ができる。イベントのトラックがあれば `名前_events(old, new, forward)` と、トラックごとの関数も。トラックの値を Finished やイベントのトラックの先で読んでいれば、その値も props になる(BP と同じく、最後の Update の値)。進め方は `play_timeline` |
| 送る変数と RPC | Replicated・RepNotify の変数は props の `=> replicated(条件, notify = 関数)`、Run on Server などのイベントは fns の `server`・`client`・`multicast`(Reliable でなければ `unreliable`)。Replicates を入れた Actor・コンポーネントは、クラスの行に `replicated` |
| 状態を持つマクロ | DoOnce・FlipFlop・Gate は、マクロ 1 つにつき bool の props が 1 つ足される(`do_once_1`・`flip_flop_1`・`gate_1`)。MultiGate は 2 つ(`multi_gate_1_data`・`multi_gate_1_started`) |
| 親から受け継いだ値 | この BP がクラスのデフォルトで変えている親のプロパティ(親の BP の変数と、詳細パネルで変えられる C++ のプロパティ)は、`defaults { ... }` に UE の文字の形で並ぶ |
| インターフェースの BP | クラスにならず、使い方(`implements` の行と `bp_fn!` での呼び方)のコメントだけのファイルになる。インターフェースは BP のまま残す |
| 構造体の変数の初期値 | UE の既定値と違う項目だけを書く(`IntPoint { x: 3, ..Default::default() }`)。アセット・クラスを指す項目がある値(データテーブルの行のハンドルなど)と、項目が `ue.rs` に出ていない構造体の値(SlateColor など)は、`defaults { ... }` に UE の文字の形で書かれる。式にできない項目(enum・物・配列など)が既定と違うときは、行末のコメントに BP の値が残る |
| マップ・集合の変数の初期値 | BP で入れてある項目を `HashMap::from([...])`・`vec![...]` で書く(項目の型は配列と同じ範囲) |
| 配列の変数の初期値 | BP で入れてある項目を `vec![...]` で書く(数・bool・文字・ソフト参照・`ue.rs` に出ている構造体の配列)。ほかの型の配列は空で始まり、BP の値をコメントで残す |
| ファイルの頭 | 親・インターフェース・コンポーネント・入力のノード・Timeline の一覧、書けた関数の数(`written by machine: 7 of 7 functions`)、`cargo check` の結果 |

書き終えた後、出力はその場で `cargo check` に掛かる。通らなかった関数だけが `todo!()` に戻り、コンパイラの 1 行とその行の文字が理由として残る。機械が書いた本体も、コメント(`what the machine wrote`)で残るので、その 1 行を直して戻せる。頭の行が `cargo check: passed` なら、そのファイルはそのままコンパイルが通る。初回は molt のコンパイルで 1 分ほど、2 回目からは数秒。`molt.BpToRust <パス> -nocheck`(コマンドレットは `-NoCheck`)で省ける

機械が書くノード

| 種類 | Rust での形 |
|---|---|
| UE の関数の呼び出し | `ue.rs` の同じ関数。計算のノードのうち足し算・比較・Lerp・Abs などは Rust の演算、割り算は `bp_divide`(0 で割ると 0。BP と同じ) |
| 変数の読み書き | 自分の変数は `self.name().get()`・`.set()`、親やほかの物の変数は `ue_prop!` |
| Branch・Sequence・Switch(enum・整数・文字列) | `if`・並べた文・`match` |
| Cast | `cast_ue::<T>()`。BP で作ったクラスへは `cast_class::<一番近い UE の型>("クラスのパス")` |
| ForEachLoop・ForLoop・WhileLoop、中断つき(With Break)、逆順の ForEach | `for`・`while`。Break は、その輪を抜ける `break 'loop_1` |
| DoOnce・FlipFlop・Gate | props の印を見る `if`。Reset・Open・Close・Toggle は印を書き換える |
| MultiGate(イベントグラフの物) | 通した出口の印を props に持ち、選んだ番号の `match`。StartIndex・IsRandom・Loop・Reset は BP と同じ決まり |
| Make・Break・ピンを分けた構造体・Select・Make Array | 構造体の式・項目の読み出し・`if` か `match`・`vec![]` |
| Format Text(書式をピンに書いてある物) | `format!` |
| 配列の Length・Get・Contains・Find・Identical・Random Array Item・Add・Add Unique・Insert・Set Array Elem・Append・Remove Item・Remove Index・Clear | `Vec` の操作。中身を変える物は、配列が変数のときだけ |
| 集合の Add・Add Items・Remove・Contains・Length・To Array・Clear | `Vec` の操作(集合は `Vec` で持つ)。中身を変える物は、集合が変数のときだけ |
| マップの Add・Remove・Find・Contains・Keys・Values・Length・Clear | `HashMap` の操作。中身を変える物は、マップが変数のときだけ |
| `++`・`--`(Increment Int など)、Set (by ref)、マクロの中の Assign | 変数への 1 行(`self.n().set(i32::wrapping_add(self.n().get(), 1));`)。マクロの中のローカル変数は、イベントグラフなら props(`macro_local_1`)、関数のグラフなら関数の頭の `let mut`(BP の持ち方と同じ) |
| To Text(整数・実数・文字・名前) | `KismetTextLibrary::conv_int_to_text`・`conv_double_to_text`(桁と区切りは BP のノードの既定)・`String::from` |
| ベクトル × 数、数をベクトルのピンへつないだ変換 | `(v * n)`・`Vec3::new(n, n, n)` |
| 乱数のストリームを読む Pure のノード | `{ let pure_out = ...; self.seed().set(pure_out.1); pure_out.0 }`。進んだストリームを変数へ書き戻してから値を返す |
| `ue.rs` に出ていない C++ の関数(運べない出力・戻り値をどこにもつないでいない物) | クラスのパスと名前で `bp_fn!` |
| この BP の関数・カスタムイベント | `self.name(...)`。RPC のイベントは `rpc!(self.name(...))` |
| ほかの BP の関数 | `bp_fn!` |
| 親の関数の呼び出し(Parent: 関数名) | `parent_fn!(self, "親のパス", "名前", (引数))`。親が C++ のクラスで中身の無いイベント(BeginPlay など)なら、何も書かれない(呼んでも何も起きないため) |
| 親が BP のとき | ファイルの頭に `blueprint_parent!` の行が付く。BP が BeginPlay を書いていなくて、機械が `begin_play` を足したときは、親の BP の BeginPlay を呼ぶ行も入る |
| Set Members in Struct | 構造体を写しに取り、ピンが出ている項目だけ書き換えて、入力が読んでいた変数へ書き戻す。入力が配列の変数の項目(Get (a ref))なら、配列の中のその項目を入れ替えて、配列の変数へ書き戻す |
| Subsystem を引くノード(Get EnhancedInputLocalPlayerSubsystem など。GameInstance・World・LocalPlayer・Engine の物) | `bp_fn!(Object::NULL, "/Script/Engine.SubsystemBlueprintLibrary", "GetLocalPlayerSubsystem", (Some(self), load::<Object>("クラスのパス")) -> Option<型>).flatten()`。UE がこのノードを展開して呼ぶ関数を、同じ引数で呼ぶ。エディタの Subsystem は書かれない |
| 構造体のピンに書いた値(ベクトル・回転・色・トランスフォームのほか、`ue.rs` に出ている構造体) | `型 { 項目: 値, ..Default::default() }`。書いていない項目は UE の既定で、Rust の既定(0・false・空)と違う項目だけが出る |
| 出力が 2〜4 個の関数 | 戻り値が組の fns(`-> (bool, Vec3)`)。Return のノードは `return (値, 値);`、呼ぶ側は出力のピンを組の要素(`.0`・`.1`)で読む |
| Get Class Defaults | `ue_prop!(class_default(クラス) の物, "クラスのパス", "変数", 型).get()`。クラスは、ピンで選んだ物も、つないだ物(クラスを入れた変数)も書かれる |
| Get Data Table Row | `table_row::<行の構造体>(表, 行の名前)` を読み、あれば Row Found、無ければ Row Not Found の側へ進む `if`。行が無かったときの出力は 0 の値 |
| 非同期のノード(AI Move To・Play Montage・Async Save Game to Slot など、出口が後から鳴る物) | 元の関数を名前で呼んで仲立ちの物を作り(`bp_fn!`)、出口ごとの続きをこのクラスの関数にして `bind` し、最後に `Activate` を呼ぶ。足した関数は `fns` に並び、引数はその出口が渡す値 |
| Async Load Asset・Async Load Class Asset・Async Load Assets | `spawn_task` の中で `load_async` を待ち、読み終わったら Completed の続き(`load_asset_completed(loaded)` という関数になる)を呼ぶ。ノードのすぐ後ろの続きは、待たずに進む。Async Load Assets は並びを 1 つずつ順に読む(BP はまとめて読み始める。結果の並びは同じで、読めなかった物は空の物で残る) |
| ソフト参照の変数・ピン | `String`(指す先のパス)。ソフト参照を受ける UE の関数(Load Asset Blocking など)へ、そのまま渡る |
| 無効にしたノード | 実行線を素通しにする(BP のコンパイルと同じ)。中身が空のカスタムイベントは、空の関数になる(ほかから呼ばれる名前なので)。無効のイベント(新しい BP に UE が置く半透明の BeginPlay・Tick)は関数にしない |
| イベントディスパッチャーの Call・Bind・Unbind・Unbind All | `self.name(...)`・`obj.bind("名前", self, "rust_fn")`・`obj.unbind(...)`・`obj.unbind_all("名前")` |
| ほかの BP のイベントディスパッチャーの Call | `call_event!(obj, "クラスのパス", "名前", (引数))` |
| インターフェースの関数の呼び出し(Message のノード)・Does Implement Interface | `bp_fn!(obj, "インターフェースのパス", "名前", (引数))`・`obj.implements("パス")` |
| この BP が実装するインターフェース | クラスの行の次の `implements { ... }` と、インターフェースの関数と同じ名前の fns |
| Add Component | `add_component_at`(場所つき)・`add_component_with` |
| Spawn Actor from Class | `spawn_class`。クラスのピンに変数がつながっていれば、その値を渡す。Expose on Spawn の変数を渡す物は `spawn_class_with` |
| Create Widget・Construct Object from Class | `create_widget_of`・`new_object_of`。Expose on Spawn の変数は、作った次の行で入れる |
| Set Timer by Event(相手がこの BP の入力なしのイベント) | `self.set_timer("関数", 秒, 繰り返すか)`。ハンドルを使っていれば `self.set_timer_handle(...)` で、ハンドルを取るノード(Clear and Invalidate Timer by Handle・Is Timer Active by Handle など)は `KismetSystemLibrary` の関数になる |
| 参照渡しの入力がある関数(入力のピンが変数を読んでいる物) | 返ってきた値を、その変数へ書き戻す行が続く(BP は変数そのものを書き換える) |
| Delay・Latent の関数 | `delay(...).await`・`latent(|info| ...).await`。そこから後ろは `spawn_task(self, async move { ... })` に包まれる。包まれるのは、待ちの行からその囲み(Branch・Switch・DoOnce の中)の終わりまで。待ちより前の手順は、呼ばれたその場で動く。Sequence の出口の中の待ちは、その出口の終わりまでで、次の出口は待たずに走る(BP と同じ)。for・while の中の待ちは、その文の頭から関数の終わりまでが包まれる |
| Timeline(float・ベクトル・色・イベントのトラック、Play・Play from Start・Reverse・Reverse from End・Stop・Set New Time、ループ、自動で始まる物、長さが最後の鍵の物) | 上の表の関数。自動で始まる物は `begin_play` の頭で始める |
| 実行線を前の手順へ戻して作った輪 | 戻ってくる先から後ろを `'wire_1: loop { ... }` で囲み、戻る線が `continue 'wire_1;`、道の終わりが `break 'wire_1;` になる |
| 畳んだグラフ・ほかのマクロ | 中身をその場に展開する |

書かれない物(その関数は `todo!()` になる)

- C++ で宣言したデリゲートの Call
- Timeline の Direction の出力、Timeline とつながっていない別のイベントから読むトラックの値、重み付きの接線を持つカーブ、Timeline のコンポーネントの関数(Set Play Rate など)
- 関数のグラフの中の MultiGate(BP は関数を抜けると通した出口を忘れる)、Sequence の出口・輪の中・switch の中から、その外へ実行線を戻して作った輪(BP は Sequence の残りの出口を、戻った回数だけ後で実行する。Rust の `continue` と回数が合わない)
- 戻り値のある関数の中の待ち、Rust のクラスを親にした BP の、親の関数の呼び出し
- 書式をつないで渡す Format Text、Size to Fit を入れた Set Array Elem
- 変数でない配列(関数の戻り値など)の項目を渡した Set Members in Struct(BP は項目そのものを書き換える)、変換している BP 自身のデフォルトを読む Get Class Defaults(Rust にした後は props の初期値を書く)
- 行の構造体に Rust の型が無い Get Data Table Row(表をつないで渡し、出力をどこにもつないでいない形など)
- 非同期のノードの出口の続きが、そのノードより前の手順の出力を読む形(続きは別の関数になる。変数に入れておけば読める)
- 参照渡しの関数の入力へ書き込む形(Rust の fn は呼んだ側の変数を書き換えられない)、非同期のノードの出口の値のうち `ue.rs` に出ていない enum を読む形(AI Move To の Movement Result。読んでいなければ書かれる)、Enhanced Input のアクションの値を読むノード
- 入力のノード(キー・入力アクション)。入口として書かれず、ファイルの頭に `// input:` で並ぶ。tick の中で `key_pressed` を聞くか、入力は UE の側に残してそこから fns を呼ぶ
- `ue.rs` に出ていない関数(理由は `molt/ue_skipped.txt`)

BP と形が変わる所

| BP | 出力された Rust |
|---|---|
| コンポーネントの木とコンストラクションスクリプト | `begin_play` の頭で組む・走る。エディタに置いた時点では、まだ組み上がらない |
| Delay | 待っている間にもう 1 度呼ばれると、BP は後の呼び出しを捨てる。Rust は呼ばれた分だけ待つ |
| RepNotify の変数に書く | 書いた行の次に、OnRep の関数を呼ぶ行が入る。BP の Set w/ Notify は書いたその場でも OnRep を呼ぶが、Molt の `notify` は値が届いた側でだけ呼ばれるため |
| Format Text | 数は Rust の書き方で出る。BP は 1000 を「1,000」と区切る |
| Set Timer by Event | 同じイベントに 2 回掛けると、BP はハンドルを入れる先が別なら 2 つとも動く。Rust は後の 1 つだけが残る(タイマーは関数ごとに 1 つ) |
| 出力が 5 つ以上か、出力の型が `ue.rs` に無い関数 | 戻り値なしで書かれ、BP の出力がコメントで残る。親の関数の上書き・インターフェースの関数なら、fns の名前の後ろに `_impl` が付き、その名前での呼び出しは届かない(Rust の fns の組は 4 個まで) |
| クラスやアセットを指す変数の初期値 | props の行には書けないので、`defaults { ... }` に UE の文字の形で書かれる(props の行は None のまま) |
| Create Widget | Owning Player のピンは使わず、自分を渡す |
| 集合(Set) | `Vec` で持つ。並びは足した順 |
| ほかのイベントの出力を読む所 | BP は、そのイベントが前に鳴ったときの値を読む。Rust では props(`last_<イベント>_<ピン>`)に置き、鳴ったイベントの頭で写す |
| マップ(Map) | `HashMap` で持つ。並びは入れた順にならない(Keys・Values・ForEach の順が BP と違う) |
| Rust に運べない型の入力を持つイベント・関数 | その入力を省いた fn になり、メモが残る。中身でその入力を読んでいる関数は書かれない |
| 親が Rust の親にできないクラス(エディタ専用のクラスなど)の BP | ファイルの頭に、BP のまま残す旨が出る |
| 名前 | 変数と関数の名前が重なると関数の側に `_fn`、変数どうしが重なると後の物に `_2`、Rust の予約語(`box`・`type` など)は後ろに `_` |
| Rust に型が無い物(BP で作ったクラスなど) | 型がある一番近い親で受け、行の後ろに BP の型が残る |
| 文字で渡したアセット | `load("パス")` と `add_component_with` の値にあるアセットは、ほかから参照されていなければパッケージに入らない。プロジェクト設定の Additional Asset Directories to Cook に入れる |

`todo!()` になった関数の手順の読み方

```
// BP: EventGraph / Open Door
//   not written by machine: the timeline Door Control: a curve has weighted tangents (molt::curve_value does not follow them)
//   1. Door Control (Timeline: molt::play_timeline)(New Time = 0.0) <- Play
//     Update:
//       2. Set Relative Location [SceneComponent::K2_SetRelativeLocation](Target = Door, New Location Z = Lerp(A = Closed Position Z, B = ..., Alpha = [1].New Track 0), ...)
```

- 1 行は「番号. ノードの題 [クラス::関数](入力 = 値)」。値は、つながった先の式・変数名・前の手順の出力(`[1].New Track 0`)・ピンの既定値
- 実行線が分かれるノードは、出口ごとに字下げして続く。もう通った手順へ戻る線は `-> 番号`
- `[クラス::関数]` は UE の関数の名前。`ue.rs` では snake_case で、先頭の `K2_` は取れている。この BP 自身の関数は `[self.名前]`
- 手順のコメントでは、マクロと畳んだグラフは題だけが出る

エンジンのテンプレートの扉の BP(コンポーネントの木・コンストラクションスクリプト・Timeline・重なりのイベント・Add Component)は、7 つの関数が全部書かれた。出力を手直しせずにゲームへ入れ、元の BP と並べて動かすと、組み上がったメッシュの置き方、開いた・閉じた場所、扉を 2 枚にしたときの板の場所が同じになった

送る変数・RPC・DoOnce・FlipFlop・Gate・Format Text・マップ・集合・配列・中断つきの輪・Set Timer by Event・Construct Object・クラスを入れた変数からの Spawn と Construct・Expose on Spawn・ほかの BP のイベントディスパッチャーの Bind と Call と Unbind と Unbind All・インターフェースの関数の呼び出し・タイマーのハンドル(掛ける・聞く・ハンドルで止める)・MultiGate(Reset つき)・Set Members in Struct・Get Class Defaults・Get Data Table Row(行の構造体はエディタで作った物)・非同期のノード(Async Save Game to Slot)・Timeline(ループして自動で始まる物、ベクトルと色とイベントのトラック、Set New Time)・実行線を戻して作った輪・Create Widget・ソフト参照の変数と Async Load Asset・Async Load Class Asset を 1 つに集めた BP は、39 個の関数が全部書かれた。元の BP と同じ順にイベントを呼ぶと、終わりの変数の値が全部同じになった。親の BP の関数を上書きして Parent のノードで親を呼ぶ子の BP も、書かれた物が元と同じ値を返した。1 台で動かした結果で、ネット越しの動きは見ていない

BP を消さずに進めるときは、Rust のクラスを作って BP の親をそれに替え、関数を 1 つずつ Rust へ移して BP のグラフから消す。BP は、詳細パネルの値とほかのアセットからの参照を持つ殻として残る

書き直した Rust が元の BP と同じ結果になるかを、動かして比べる

- PIE 中に `molt.BpCompare /Game/Folder/BP_Name RustTypeName`。BP と Rust のクラスを 1 つずつ用意し(Actor は置く。コンポーネントは空の Actor に付ける。ウィジェットは作って画面に足す。ほかの UObject は作るだけ)、同じイベントを同じ順に呼び、BP の変数と同じ名前の props を比べる。結果はログの 1 行と `Saved/Molt/BpCompare.json`
- 呼ぶのは、BP に書いたイベントと関数のうち、入力の無い物を名前の順に全部。後ろに名前を並べると、その順にそれだけを呼ぶ。入力のある物は `TakeHit(5)`・`MoveTo((X=1,Y=2,Z=0),true)` のように値を付けて書く(空白は入れない。値は詳細パネルのコピーと同じ書き方)。同じ値が BP と Rust の両方に渡る。戻り値と出力も比べ、違えば `(returned)` という名前で出る。数を書くと、呼んだ後に待つ秒数(既定は 1。Delay やタイマーの続きを待つ)
- 結果は待ってから書かれる。打った時点で `result` が `running` になり、終わりで `same`・`same_but_incomplete`・`different`・`destroyed` に変わる。比べずに断ったとき(ゲームが動いていない・見つからない・2 つの種類が違う・抽象クラス・AnimInstance のように決まった物の中でしか作れないクラス)は、すぐ `refused` と理由(`why`)が書かれる。`seq` は打つたびに進む(エディタを開いている間の通し番号)
- 呼ぶたびに比べるので、最初に違いが出たイベントと変数が `first_difference` に入る。ログは `same`・`same as far as compared, but not everything was compared`(呼べなかったイベントか Rust に無い変数がある)・`different ... first after <イベント>: <変数>` のどれか
- 名前は、大文字小文字・空白・`_` を無視して合わせる(`Split Door` と `split_door`)。Rust のクラスが BP を親にしている(`blueprint_parent!`)ときは、親の BP の変数も比べる。物を指す変数は、同じ種類の物を指しているかだけを見る。小数は型の幅の差を許す
- マップと集合は、並びを無視して比べる。名前を並べないとき、BP が中身を書いていないインターフェースの関数(Rust に無い物)は数えない
- 2 つは離して置くので、場所に頼る処理はその分だけ違って出る。乱数を引く処理も違って出る。ウィジェットは、Rust のクラスにデザイナーの木が無いので、部品を読む処理が違って出る。StateTree のタスクや通知のように、エンジンが呼ぶイベントしか持たない物は、初期値だけを比べる。遊び手の入力・ほかの物から呼ばれて進む処理は、この道具では動かない。物を引数に取る関数は呼べない(値を文字で書けない)

### 設定

| 場所 | 項目 | 既定 | 中身 |
|---|---|---|---|
| プロジェクト設定 | Enabled | オン | オフにすると wasm を読まず、Rust のクラスも作らない。オフのままレベルを開くと、置いてある Rust のクラスの物はレベルから消える。そのまま保存しない |
| | Workspace | `Molt` | Cargo.toml のあるフォルダー。そこに Cargo.toml が無ければ、起動時にプラグインの雛形が写される。Cargo.toml を自分で先に置くと何も写されず、molt・sample も来ない |
| | Package | `game` | wasm にするパッケージ。wasm と形の控えの名前になる |
| | Shared Wasm Dir | `Molt` | 全員で使う wasm の置き場。変えるとパッケージに入らないので、変えない |
| | Call Time Limit Seconds | 5 | Rust の 1 回の呼び出しを止める秒数。0 で止めない |
| | Binding Classes | `*`(全部) | `ue.rs` に書き出す UE のクラス・構造体・enum。絞ると、`ue.rs` が変わった直後と初回のコンパイルが短くなる |
| エディタの環境設定(人ごと) | Build On Save | オン | 保存で自動ビルド |
| | Build Delay Seconds | 0.1 | 保存が止んでから待つ秒数 |
| | Build On Startup | オン | 起動時に 1 回ビルド |

どちらも Plugins → Molt にある。2 つのビルドをオフにしても、`Molt` に置いてある wasm でそのまま動く。Rust を入れていない人は何も変えなくてよい。cargo が見つからなければビルドせず、通知も出さない(ログに 1 行。書き換えはできない)

### 未対応

作っていない物

- Win64 以外のプラットフォーム。家庭用ゲーム機も含む(パッケージは JIT を使わない形にしてあるが、対象にしていない)
- エンジンの側(`Engine/Plugins/Marketplace`)に入れる置き方。プロジェクトの `Plugins` に入れる
- UserWidget の子(CommonUI の部品など)を親にした Rust のクラス
- Rust で FastArray(FFastArraySerializer)を作ること。C++ の USTRUCT で作り、props の型にする。Rust の Vec の props を送ると、1 つ変えても配列ごと比べる
- 専用サーバー(Dedicated Server)のビルド
- マップのキーに小数・構造体。fns の `options_enum!` の型の引数と、参照で返す引数
- Rust で構造体・UENUM を UE に作ること。props と fns で使えるのは `ue.rs` にある UE の構造体と enum。一覧から選ぶ値は [一覧から選ぶ props](#一覧から選ぶ-props) の `options_enum!` で書く(UE には文字列で見える)。UENUM や構造体が要るときは C++ かエディタで作る
- UserWidget のキー・マウスの移動・ホバーのイベント
- WBP を親にした Rust のクラス
- async を取り消す口
- パッケージ版での wasm の差し替え
- Anim Blueprint・Control Rig のコンパイルでの、エンジンの ensure を避ける作り。親がネイティブの Rust のクラスを使う BP がそれらに頼っていると、そのコンパイルで ensure がログに 1 回出る(動きは変わらない)

## 5. ビルドと配布

### 成果物の関係

![ソースと生成物](figures/build-artifacts.svg)

| 生成物 | いつ作られるか | 置き場 | 版管理 |
|---|---|---|---|
| `ue.rs`・`ue_skipped.txt` | `molt.GenBindings` を流したとき。自動では流れない | `Molt/molt` | 入れる |
| `ue_project` | このプロジェクトの型が変わったとき(起動時・Live Coding の後・構造体と enum のアセットの保存)と `molt.GenBindings` | `Molt/ue_project` | 入れる |
| cargo の出力 | `.rs`・`Cargo.toml` の保存、エディタと `-game` の起動時、`molt.Build` | `Molt/target` | 入れない |
| 全員で使う wasm、形の控え | 差し替えが通ったとき。`-game` は、起動時にビルドした物が読めたときも | `Molt/game.wasm`・`game.shape` | 入れる |
| 出荷用の wasm | エディタと `-game` の裏(全員で使う wasm が変わって 15 秒後)、`molt.BuildRelease`、パッケージのクックの頭。Shipping 用も同じ時に作る | `Molt/game.release.wasm`・`Molt/game.shipping.wasm`・`Molt/game.release.hash` | 入れる |
| パッケージに組み込む C | パッケージの C++ のビルドの前(uplugin の PreBuildSteps が `Tools/MakeW2C.py` を流す) | `Intermediate/MoltW2C` | 入れない |
| プラグインの DLL | プロジェクトのビルド | プラグインの `Binaries` | |

- Binding Classes を変えたら、書き出してからビルドする(別の段)
- 全員で使う wasm と形の控えを書くのは、起動している UE(エディタか `-game`)。読めて動いた wasm だけを写す。`Molt` で `cargo build` を流しただけでは変わらない
- エディタの cargo は開発用の設定(最適化なし、行の表と変数の情報あり)で流れる。全員で使う wasm へ写すときに行の表と変数の情報(`.debug_*`)を外す。最適化していないので、Rust の重いループは約 13 倍遅い。出荷には release でビルドした `game.release.wasm` を使う
- チームで使うときは `Molt` フォルダーを版管理に入れる。Rust を入れていない人も、その wasm で動く

### 形の控え

Rust のクラスの形だけを書いたテキスト(`.shape`)。Rust のクラスは wasm を読んで初めてできるので、wasm が無い・壊れている・版が違う起動では、クラスを指しているアセットが外れる(WBP と BP は親が None になり、レベルに置いた物は消える)。その状態で保存すると戻せない。控えがあればクラスだけは作られ、アセットは元のまま読める。関数は、wasm が読めるまで動かない

手では書き換えない。エディタが、起動時と差し替えが通るたびに wasm に合わせて書く

| 順 | 起動時に読む物 | 読めたとき | ログ(LogMolt) |
|---|---|---|---|
| 1 | `Molt/game.wasm` | クラスができて動く | `loaded at startup` |
| 2 | `Molt/game.shape` | クラスだけできる | Error `the shared wasm could not be loaded (...). The Rust classes were created from ...` |
| 3 | 配る控え(プラグインの `Rust/sample/sample.shape`。見本のクラスの形) | 見本のクラスだけできる。エディタは続けて最初のビルドを流す | Warning `there is no shared wasm yet (...)` |
| 4 | どれも無い | Rust のクラスは無い。Rust のクラスを使うレベル・BP・WBP を保存しない | wasm はあるのに読めないときだけ Error |

### エディタと配布版の違い

| 項目 | エディタ(PIE・`-game`) | パッケージ版 |
|---|---|---|
| wasm | `game.wasm` を起動時に読み、その後は保存で差し替わる。`-game` は起動時にビルドしてから読む([ホットリロード](#ホットリロード)) | EXE に組み込んだ物。ファイルの wasm も形の控えも読まない |
| 長すぎる呼び出し | 既定 5 秒で止める | 止めない |
| 行で止める | PIE で使える | 無い |
| 部品の名前の契約の照合 | WBP のコンパイル時と、差し替え時 | しない |
| `ue.rs` の書き出し、点検 | 使える | 無い |
| ログ | LogMolt に出る | Development は出る。Shipping は出ない |
| 起動の引数 `?game=` | 効く | Development は効く。Shipping では効かない |
| セーブの場所 | プロジェクトの `Saved/SaveGames` | Development はステージ先の `Saved`、Shipping は `%LOCALAPPDATA%\<プロジェクト名>\Saved` |
| メッシュの当たり判定 | メッシュのコンパイルが終わるまで無い(最初の数フレーム) | 最初からある |

Shipping で動きを外から確かめたいときは、ログの代わりにセーブファイルなどの印を残す(Shape Rush の `-MltDemo` がこの形)

ビルドの種類で、Rust のコードを入れる・入れないを分ける(UE の `WITH_EDITOR`・`UE_BUILD_SHIPPING` に当たる)

| 書き方 | 入るビルド |
|---|---|
| `molt::editor_only! { ... }` | エディタ(PIE・`-game`)だけ |
| `molt::not_shipping! { ... }` | エディタと、Shipping 以外のパッケージ。Shipping には入らない |
| `if !molt::SHIPPING { ... }` | 同上。式の中で分けたいとき |

- 入らないビルドでは、中身ごと無かったことになる(コンパイルされず、EXE に文字も残らない)。中には文も fn・impl も書ける
- uclass! の fns・commands に書いた関数は、Shipping でも本体が要る。包むのは関数の中身
- Shipping 用の wasm(`Molt/game.shipping.wasm`)は、出荷用の wasm と同じ時に自動で作られる。パッケージのビルドが構成を見て使い分ける

### パッケージの手順

UE のふつうの手順に、下の 1 が加わる。別に入れる物は無い(wasm2c は最初のパッケージのときに、同梱した wabt のソースから MSVC で作る(1 分ほど)。Python は UE に入っている物を使う)

1. 文字のパスで読む WBP と BP、Rust だけが使うエディタで作った構造体・enum があれば、そのフォルダーを「常にクックするフォルダー」に入れる。見本を入れるなら `/Molt/ShapeRush`・`/Molt/UIPlayground`・`/Molt/ClassGallery`
2. パッケージする

```txt
<エンジン>\Engine\Build\BatchFiles\RunUAT.bat BuildCookRun -project=<.uproject> -noP4 -platform=Win64 -clientconfig=Development -build -cook -stage -pak -stagingdirectory=<出力先>
```

パッケージのビルドの中で起きること。行はパッケージの出力(UAT のログ)に `Molt:` と `wasm2c:` で出る

- C++ のビルドの前に、プラグインの PreBuildSteps が release の wasm を作り(`cargo rustc --release --crate-type cdylib`。wasm だけを作る指定で、クレートをまたぐ最適化が効く)、`wasm2c` で C にする(`Intermediate/MoltW2C`)。C++ のビルドがそれを EXE に組み込む
- Rust の無い機械と、cargo が通らないときは、版管理に入っている `Molt/game.release.wasm`(Shipping は `game.shipping.wasm`)を C にする(Warning が出る)。それも無ければビルドが止まる。`game.release.wasm` は、Rust のあるエディタが裏で今のソースに合わせる(環境設定の Build Release In Background)。`molt.BuildRelease` とクックの頭でも作られる
- `game.release.wasm` が今の Rust のソースから作られていないときは、`Molt: warning: the committed ... was built from older Rust sources` が出る。パッケージは止まらず、古い Rust の動きのまま入る。Rust のある機械でエディタを開いて少し待つか `molt.BuildRelease` を流し、`game.release.wasm` と `game.release.hash` を版管理に入れる
- Rust のワークスペース(`Molt/Cargo.toml`)が無いプロジェクトでは何もしない
- パッケージ版は、全部のモジュールを読み終えた所(エンジンの初期化より前)で Rust のクラスを作る。エンジンの初期化の途中で読まれるアセット(ほかのプラグインが早くに読む WBP など)も、Rust のクラスを親にできる

「常にクックするフォルダー」を `Config/DefaultGame.ini` に直接書くとき

```txt
[/Script/UnrealEd.ProjectPackagingSettings]
+DirectoriesToAlwaysCook=(Path="/Game/UI")
```

Shipping で出す画面は、`Config/DefaultEngine.ini` の `[/Script/EngineSettings.GameMapsSettings]` で決める。`GlobalDefaultGameMode=/Script/MoltGame.PlaygroundMode` のように既定の GameMode を書くか、`GameDefaultMap=` に GameMode Override を持つレベルを書く。レベルを作らずに済ませるなら、`GameDefaultMap=/Engine/Maps/Entry.Entry` と既定の GameMode の組でよい(どちらの形も Shipping で確かめた)

出荷の前に、パッケージした EXE を 1 回起動して、Rust の側が動くことを見る

### パッケージに入る物

![配布と起動時に読む物](figures/package-startup.svg)

| 物 | 入り方 | 置き場(ステージ先) |
|---|---|---|
| wasm(C にした物)と wasm2c のランタイム | ゲームの EXE に組み込まれる | ファイルは無い |
| wabt の `LICENSE` | 自動で入る | `<プロジェクト名>/Plugins/Molt/Source/ThirdParty/wabt/` の下 |
| Rust のクラスを親にした WBP・BP、レベル | ふつうのアセットとしてクックされる | pak の中 |

- wasm・形の控え・`wasmtime.dll` はパッケージに入らない(wasmtime はエディタだけで使う)
- Rust の側が入っているかは、Development のログの `LogMolt: wasm2c: running the compiled-in wasm` で見る。出ないときは、プラグインが `<プロジェクト>/Plugins` にあるかを見る(`AdditionalPluginDirectories` でプラグインのフォルダーそのものを指した形では入らない。[導入](#導入))
- この仕組みはプロジェクトのターゲットのビルドで効く。C++ プロジェクトが前提なのはこのため
- ライセンスの表記は [Readme.txt](../Readme.txt) の「ライセンス」


## 付録 やりたい事から引く

説明は各節にある。ここは節への道だけ

### 画面を見ずに回す(スクリプト・AI)

| やりたい事 | 節 |
|---|---|
| ビルドの結果をファイルで読む(`LastReload.json`) | [スクリプトや AI から動かす](#スクリプトや-ai-から動かす) |
| クラスと BP の一覧をファイルに書く(`molt.Dump`) | [スクリプトや AI から動かす](#スクリプトや-ai-から動かす) |
| 今の props の値をファイルに書く(`molt.Props`) | [スクリプトや AI から動かす](#スクリプトや-ai-から動かす) |
| 書き直した Rust を元の BP と動かして比べる(`molt.BpCompare`) | [Blueprint を Rust に書き直す](#blueprint-を-rust-に書き直す) |
| BP を Rust にする(`molt.BpToRust`) | [Blueprint を Rust に書き直す](#blueprint-を-rust-に書き直す) |
| PIE を始める・終える、BP をコンパイルする(`molt.Test.*`) | [スクリプトや AI から動かす](#スクリプトや-ai-から動かす) |
| 続けて書き換える間、自動ビルドを止める(`.molt-hold`) | [ホットリロード](#ホットリロード) |
| UE なしでロジックをテストする(`cargo test`・`molt::mock`) | [テストを書く](#テストを書く) |
| 本物の UE の中でテストを流す(`UeTest`・`step`・`molt.Test.Run`) | [UE の中でテストを流す](#ue-の中でテストを流す) |
| プラグインの約束を点検する(`SelfTest.ps1`) | [付録 困ったとき](#付録-困ったとき) |

### 値を読む・止める

| やりたい事 | 節 |
|---|---|
| ログに 1 行出す(`log!`・`warn!`・`error!`) | [async とログと計測](#async-とログと計測) |
| 値を画面に出し続ける(`watch!`) | [async とログと計測](#async-とログと計測) |
| 値が変わったときだけログに出す(`changed!`) | [async とログと計測](#async-とログと計測) |
| 式と値をログに出す(`trace!`) | [async とログと計測](#async-とログと計測) |
| 行で止めて変数を読む(`molt.Break`) | [行で止める](#行で止める) |
| Rust が止まったときに何が起きるか | [ホットリロード](#ホットリロード) |
| 消えた物を呼んでいる所を見つける(LogMolt の Warning・`molt.WarnGone`) | [呼んでも何も起きない](#呼んでも何も起きない) |

### 速くする

| やりたい事 | 節 |
|---|---|
| 関数ごとの時間を計る(`molt.Profile`・`scope!`) | [async とログと計測](#async-とログと計測) |
| 数千体を 1 つの tick で回す | [数の多い物を動かす](#数の多い物を動かす) |
| 重い計算を C++ に出す(`MLT_HOST`) | [C++ の関数を直に呼ぶ](#c-の関数を直に呼ぶ) |

### UE とつなぐ

| やりたい事 | 節 |
|---|---|
| UE の関数・プロパティを呼ぶ | [UE の関数を呼ぶ](#ue-の関数を呼ぶ) |
| 呼べる型を増やす(`molt.GenBindings`) | [UE の関数を呼ぶ](#ue-の関数を呼ぶ) |
| プロジェクト設定(DeveloperSettings)を読み書きする | [UE の関数を呼ぶ](#ue-の関数を呼ぶ) |
| コンソールコマンドと Subsystem を書く | [Subsystem とコマンド](#subsystem-とコマンド) |
| BP から呼べる関数を書く | [関数ライブラリ](#関数ライブラリ) |
| BP・C++ のクラスを親にする | [継承](#継承) |
| インターフェースを実装する・呼ぶ | [インターフェース](#インターフェース) |
| マルチプレイヤーで値と呼び出しを送る | [レプリケーションと RPC](#レプリケーションと-rpc) |

### 配る

| やりたい事 | 節 |
|---|---|
| Rust の無い機械でパッケージする | [パッケージの手順](#パッケージの手順) |
| デバッグ用のコードを Shipping から外す(`not_shipping!`) | [エディタと配布版の違い](#エディタと配布版の違い) |
| どのファイルがいつ作られるか | [成果物の関係](#成果物の関係) |
| パッケージに入るファイル | [パッケージに入る物](#パッケージに入る物) |
| まだ作っていない機能 | [未対応](#未対応) |

## 付録 困ったとき

見る場所は、出力ログの `LogMolt` と右下の通知。Shipping のパッケージ版はログが出ないので、Development で確かめる。プラグインの約束が今の環境で守られているかは `pwsh Tools/SelfTest.ps1`(プラグインのフォルダーで流す)

### 導入で止まる

| 起きたこと | LogMolt の行 | すること |
|---|---|---|
| 右下に `Molt: Rust classes are not running` が出たまま | `... the wasm target is not installed. Run: rustup target add wasm32-unknown-unknown` | 書いてあるコマンドを流し、通知の Build Again を押す |
| `Molt/game.wasm` ができない | `... cargo could not be started. Install Rust (rustup), ...` | Rust を入れ、ターゲットを足す。`cargo` に PATH を通してエディタを開き直す |
| 同上 | `cargo: error...` | Rust のコンパイルエラー。続く `cargo:` の行に、rustc の元の形(場所・コードの抜粋・help)が出る |
| エディタで Rust が動かない | `wasmtime.dll could not be loaded: ...` | プラグインの `Source/ThirdParty/wasmtime/lib/Win64` に DLL があるかを見る |
| Rust のフォルダーの `target` が大きくなった | - | 中はビルドで作り直せる物だけなので、フォルダーごと消してよい(`cargo clean` と同じ)。消した後の最初のビルドは数分かかる |
| パッケージのビルドが止まる | `Molt: error: the bundled wasm2c is missing` | プラグインを入れ直す(`Source/ThirdParty/wabt` が要る) |
| 同上 | `Molt: error: there is no wasm to package` | Rust を入れるか、Rust のある機械で `molt.BuildRelease` を流して `game.release.wasm` を版管理に入れる |
| プロジェクトが開けない(モジュールが無い) | | C++ プロジェクトとしてビルドする |
| 起動時に Error | `the shared wasm could not be loaded (...). The Rust classes were created from ...shape` | 形の控えからクラスだけを作った。中身は動かない。wasm を作り直す(エディタの起動時のビルドか `molt.Build`) |
| 同上 | `the shared wasm could not be loaded and there is no shape file` | クラスも作れていない。Rust のクラスを使うレベルや BP を保存しない |

### 書き換えても変わらない

| 起きたこと | 見る所 | すること |
|---|---|---|
| 保存しても何も起きない | `auto build is on hold while .molt-hold exists` | `Molt/.molt-hold` を消す |
| 同上 | 行が何も出ない | エディタの環境設定の Build On Save。プロジェクト設定の Enabled。保存したファイルが `Molt` の中か |
| 新しいクラスが UE に出ない | 並べただけでは何も出ない。そのクラスを `spawn`・`create_widget` などで作ろうとすると `... No Rust class with that name is in the wasm` | `sample::with_classes!(...)` の並びに足す |
| 差し替えたのに弾かれた | `wasm was rejected, the previous one keeps running: ...` | 理由が続きに出る |
| 同上 | `wasm has a different ABI version (wanted N)` | プラグインの C++ と `Molt/molt` の版が食い違っている。そろえてビルドし直す |

### コンパイルが通らない

`uclass!` の書き間違いの多くは、直し方の文が英語で出る(`write props { ... } before fns { ... }`、`an RPC (server) cannot return a value` など)。文の出ない物だけ挙げる

| rustc の行 | 原因 |
|---|---|
| `no rules expected props`(クラスの行の次) | クラスの行(`pub 名前 : 親;`)の終わりの `;` が無い |
| `no function or associated item named X found` | fns に書いた関数が `impl` に無い |
| `this function takes N arguments but M arguments were supplied` | fns の引数と `impl` の関数の引数が合っていない(impl の側は `self` を先頭に書く) |
| `cannot find type X in this scope`(親の位置) | 親の名前の書き間違い。Rust のクラスなら `module!` の並びでこのクラスより前に書く |
| `mismatched types`(初期値の位置) | props の初期値が型と合っていない |

### 動いている途中で止まる

| 起きたこと | LogMolt の行 | すること |
|---|---|---|
| Rust が panic した | `panic: ...`(場所つき)と `rust stopped and will be restarted next frame` | panic の場所を直す |
| 重い処理・無限ループ | `rust stopped ...`(時間切れ) | ループを直す。重い初期化なら Call Time Limit Seconds を伸ばす。Rust から呼んだ UE の処理(大きなアセットの `load` など)の時間も数える |
| async が途中で消えた | `N async task(s) were running in the previous wasm and are gone` | 差し替えでは必ず消える。きっかけのたびに始める作りにする |
| 置き直しでタイマー・デリゲートが消えた | `timer X on Y was dropped by the reload: ...`、`binding X -> Y was dropped by the reload: ...` | fns からその関数を外したため。要るなら戻す |

### 呼んでも何も起きない

消えた物・無い関数を呼んでも落ちず、理由が LogMolt に 1 行出る(消えた物の行は Shipping 以外)。直し方が行から読めない物だけ挙げる

| LogMolt の行 | 原因 |
|---|---|
| `function was not found: クラス::関数`、`the Rust wrapper does not match the function ...` | `ue.rs` が今のエンジンと合っていない。`molt.GenBindings` で書き出し直す |
| `object was not found: パス` | `load` のパスが違う。コンテンツブラウザで見える場所と名前を `/Game/Folder/Name` の形で書く。プラグインの中の物は `/プラグイン名/Folder/Name` |
| `set_timer failed (... or it takes arguments)` | 関数が fns に無いか、引数か戻り値がある。タイマーに掛けるのは `名前();` の形の関数だけ |
| `add_component failed (... or the class is abstract)`、`new_widget failed ...` | そのままでは置けない型(UE の抽象クラス)を渡した。置ける子の型にする。`new_widget` は、同じ名前で別の型の部品がもうあるときも出る |
| `クラス::関数 did nothing (called from 型::関数): the object 名前 was destroyed ...` | 覚えていたハンドルの相手が、破棄された・作り直された。相手を探し直すか、呼ぶ前に `is_valid()` で確かめる |

消えた物を呼んだときの Warning(上の表の最後の行)

- 出るのは、UE の関数・`location()`・`set_location()`・props・専用の口を、消えた物を相手に呼んだとき。行には、呼んだ Rust の関数と呼び先の名前が入る
- Shipping では出ず、コードも入らない。Shipping 以外で足しているのは、呼べなかったときの枝と、Rust の関数に入るときに名前を 1 つ覚える分だけ
- 相手が、破棄されたがまだ片付いていない物なら `the object 名前 was destroyed`、もう片付いた物や物だったことのない番号なら `the object no longer exists` と出る
- 同じ組(呼んだ Rust の関数・呼び先)は 10 秒に 1 回まで。その間に出さなかった回数は、次の行に付く
- 「無い」(`Object::NULL`)を相手にしたとき、`is_valid()`・`cast`・`cast_ue`、まとめて読み書きする `locations`・`set_locations` では出ない
- UE の関数の引数に渡した消えた物は「無い」として渡り、関数は呼ばれる。このときも出ない(専用の口は、引数が消えた物なら呼ばれず、Warning が出る)
- 消えた物を呼んで、戻り値の false / None で見分ける書き方を使うときは、コンソールで `molt.WarnGone 0` にして止める

### 形が歪む・色が出ない

Rust から部品を足して画面を組むときに起きた物

| 見える事 | 原因 | 直し方 |
|---|---|---|
| まとめて描く層(InstancedStaticMesh)の実体が潰れる・針のように伸びる | アクターに最初に足した部品が、そのアクターの根になる。大きく広げた床や水面を先に足すと、その倍率が後から足した部品の全部に掛かる | 広げる物は別のアクターに置く。または、倍率 1 の SceneComponent を最初に足して根にする |
| 層の実体が黒い・見えない | エンジンの `/Engine/EngineMaterials/EmissiveMeshMaterial` は、まとめて描く層では色が出ない(ふつうの StaticMeshComponent では出る) | 層には `/Engine/BasicShapes/BasicShapeMaterial` を使い、明るさは光で足す |
| 層の実体を動かすと、長い残像の線が出る | `batch_update_instances_transforms` の teleport を true にしている | 毎フレーム動かす層は teleport を false にする |
| 画面に、DirectionalLight が複数あるというエンジンの警告の字が出る | DirectionalLight を 2 つ置いた | 1 つにする。2 つ要るなら、主の方に `set_forward_shading_priority(1)` |
| cargo は通るのに、読み込みで失敗してクラスが出ない | UE は名前の大文字と小文字を区別しない。`hp_max` と `hpMax` のように、UE の名前に直すと同じになる props がある | 片方の名前を変える。理由は LogMolt に出る |

### UMG で起きること

| 起きたこと | すること |
|---|---|
| WBP がコンパイルエラーになる、LogMolt に WBP のパスつきの Error が出る、部品を触っても何も起きない | Rust の `widgets` に書いた名前と型の部品を WBP に置く。無くてよい部品は `Option<T>` にする |
| パッケージ版で WBP が出ない | 文字のパスで読む WBP を「常にクックするフォルダー」に入れる |
| キーが効かない | ゲームの画面を 1 回クリックする(UE の仕様) |
| ドラッグが始まらない・放しても何も起きない | fns の名前と形を見る([ドラッグとドロップを書く](#ドラッグとドロップを書く))。エラーは出ない |
| イベントが 2 回来る | 同じ処理を別の関数からもバインドしていないかを見る |
