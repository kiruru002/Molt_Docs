# Molt ガイド

版: 0.2.0(UE 5.9、Win64、Wasmtime 51.0.0、wabt 1.0.38)

[1. 何ができるか](#1-何ができるか) / [2. まず動かす](#2-まず動かす) / [3. UI を作る](#3-ui-を作る) / [4. 仕組みと仕様](#4-仕組みと仕様) / [5. ビルドと配布](#5-ビルドと配布) / [付録 困ったとき](#付録-困ったとき)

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
- レプリケーション・RPC は無い
- 実行時の速さは C++ には及ばない。tick するアクターは C++ の 1.7〜2.5 倍、BP の 0.75 倍ほどの時間がかかる(Development のパッケージ版で計測)。UE を呼ぶたびに固定費が乗るので、tick で UE を何度も呼ぶ物を大量に置くときは、よく呼ぶ物を[専用の口](#c-の関数を直に呼ぶ)にする
- パッケージ版(Development と Shipping)は、EXE に組み込んだ wasm を動かす。差し替え・行で止める・長すぎる呼び出しを止める、は無い
- プラグインは wasm を配らない。最初の wasm を作るのに Rust が要る

### 全体構成

![全体構成](figures/architecture.svg)

矢印は「使う側 → 使われる側」。太い 2 本が UE と Rust の境界。パッケージ版に入るのは MoltVM・MoltCore で、wasm は C にして MoltVM に組み込む(wasmtime.dll は入らない)。MoltEd(保存の見張り、差し替え、道具)と MoltBP(BP のメニューに Rust の fns を出すノード)はエディタだけ

## 2. まず動かす

### 導入

1. プラグインを `<プロジェクト>/Plugins/Molt` に置く(既定で有効になる)
2. プロジェクトをビルドする(エディタ用)。新しく始めるなら、プロジェクトを作るときに C++ を選ぶ(Games → Blank、Project Defaults を C++)。BP だけのプロジェクトは、先に C++ のクラスを 1 つ足す
3. エディタを開く。プロジェクト直下に `Molt` フォルダーができ、cargo が 1 回走って `Molt/game.wasm` ができる。初回の cargo は 1〜2 分かかる(UE の関数の包み `ue.rs` が大きいため。2 回目からは 1 秒ほど)

プラグインを別のフォルダーに置き、`.uproject` の `AdditionalPluginDirectories` にそのフォルダーそのもの(`.../Molt`)を書く形でも、エディタは動く(別のプロジェクトがビルドした DLL を読んで動く)。ただし UE のビルドは、書いた場所の子のフォルダーからプラグインを探すので、この形ではプラグインを見つけない。パッケージは失敗せずに終わるのに、ゲームの EXE にプラグインが入らない(Shipping で確かめた)。配るゲームは 1 の置き方にする

出力ログに `LogMolt: loaded at startup` が出れば読めている。新しいプロジェクトの初回は、cargo が終わるまでの間に Warning `there is no shared wasm yet` が先に出る(正常な流れ)。出ないときは [導入で止まる](#導入で止まる)

`Molt` フォルダーが、このプロジェクトの Rust の全部。プラグインの中は書き換わらない

| 中身 | 何か | 版管理 |
|---|---|---|
| `Cargo.toml` | ワークスペースの定義。最初に 1 回だけ写され、その後は自分の物。クレートを足してよい(プラグインを上げても上書きされない) | 入れる |
| `game` | 自分のゲームのクレート。クラスはここに書く。これが wasm になる | 入れる |
| `sample`・`molt` | 見本のクレートと、Rust 側の入口(UE の関数の包み `ue.rs` を含む) | 入れる。プラグインを上げると上書きされるので、書き換えない |
| `game.wasm`・`game.shape` | 全員で使う wasm と、形の控え([形の控え](#形の控え)) | 入れる |
| `game.release.wasm` | 出荷用の wasm(最適化あり。[パッケージの手順](#パッケージの手順)) | 入れる |
| `target` | cargo の出力 | 入れない |

見本は `Molt/sample/src` にあり、`game` に取り込まれて同じ wasm に入る。レベルと WBP はプラグインの Content にある(コンテンツブラウザの設定で「プラグインコンテンツを表示」を入れると見える)

| 見本 | ソース | GameMode | レベル | WBP |
|---|---|---|---|---|
| Conveyor(いちばん小さいクラス) | `lib.rs` | | | |
| Shape Rush(ゲーム 1 本ぶん) | `arena.rs` | `ArenaMode` | `/Molt/ShapeRush/L_ShapeRush` | `/Molt/ShapeRush/WBP_ScoreBoard` |
| UI Playground(UMG のイベント) | `playground.rs` | `PlaygroundMode` | `/Molt/UIPlayground/L_UIPlayground` | `/Molt/UIPlayground/WBP_Playground` |
| Class Gallery(親にできるクラスを 1 つずつ) | `gallery.rs`・`blueprint_parent.rs` | `BP_GalleryMode`(`GalleryMode` を親にした BP) | `/Molt/ClassGallery/L_ClassGallery` | |

- Shape Rush と UI Playground は、レベルに何も置かなくても動く。切り替えは GameMode だけ。Class Gallery は同梱のレベルで動かす(GameMode が BP で、プレイヤーのコントローラー・ポーン・HUD を BP の既定値で選んでいる)
- 見本が動くのは、`game` が見本を取り込んでいる間(`game/src/lib.rs` の `sample::with_classes!`)。外した後は、クラスの殻だけが残って動かない(アセットは壊れない)

下のコマンドの `UnrealEditor.exe` は、エンジンの `Engine\Binaries\Win64` にある。`<.uproject>` はプロジェクトファイルのフルパス。エディタは閉じてから流す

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
- イベントを結ぶ設定は WBP に無い。Rust が部品を名前で探して結ぶので、詳細の Events とグラフは空のままでよい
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

部品のデリゲートに、Rust の関数を `bind` で結ぶ。結ぶのは `construct` の中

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

- 関数の引数は、デリゲートの引数と同じ並び・同じ型で書く。合わなければ結ばずに false が返り、何番目が違うかがログに出る
- `construct` は画面に出し直すたびに呼ばれるが、同じ組は 1 回しか結ばれない
- 部品が WBP に無いと、`bind` は false を返し、ログに `bind failed: ... the source or the target is gone` が出る
- ボタンの処理の中で、そのボタンがあるウィジェットを画面から外さない。印だけ付けて、次の tick で外す
- 受けた値は GameMode などの props に置き、使う側は tick でそれを読む。ウィジェットを作り直しても値が残る。出し直したときは、`construct` で `set_value` などを呼んで部品を props に合わせる
- ボタンを足すときは、Rust の `widgets`・fns・`construct` に 1 行ずつ足し、WBP に同じ名前の Button を置く。WBP に置くまでは、差し替えのたびに契約の Error が出る

結び方の決まりは [タイマーとデリゲート](#タイマーとデリゲート)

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
| タイマー・結んだデリゲート | UE | 残る(関数の名前で結んである) |
| async(`spawn_task`)の途中 | wasm のメモリ | 全部消える |
| Rust の `static`・ヒープ | wasm のメモリ | 最初からになる |

アクター・部品・ウィジェットを壊すのは UE の関数(`destroy_actor`、`remove_from_parent`)。Rust の側に解放の手続きは無い

### イベントとデータの流れ

![UMG の入力から画面まで](figures/sequence-ui-event.svg)

UI Playground の「Click me」を押したときの流れ。Rust は UE 側の props を読み書きし、字の更新は次の tick で行っている(見本の作り)

- UE 側から見ると、Rust の fns は 1 つずつが本物の UE の関数。BP・タイマー・デリゲートは、相手が Rust だと知らずに呼ぶ
- wasm の差し替えと async の 1 歩は、フレームの頭で行う。Rust の関数の途中では入れ替わらない
- ハンドルは生ポインタではない。消えた物のハンドルで呼んでも落ちず、false / None / 0 の値が返り、理由が LogMolt に出る。`Option<T>` で受けると、消えた物は None になる
- `obj.cast::<T>()` は `uclass!` の型へ、`obj.cast_ue::<T>()` は UE のクラスへ、確かめて読み替える。「無い」を渡すときは `Object::NULL`

UE の型との対応(props、fns の引数と戻り値、UE の関数の包みで同じ)

| Rust | UE |
|---|---|
| `bool` | bool |
| `i32` | int32、uint8・int8・int16・uint16、enum(数で渡る) |
| `i64` | int64・uint32・uint64 |
| `f32` / `f64` | float / double |
| `String` | FString・FName・FText(相手の型で決まる。Rust の props は FString) |
| `Vec3` / `Rot` / `Color` | FVector / FRotator(度)/ FLinearColor |
| `Actor` などのハンドル、`Option<ハンドル>` | UObject のポインタ、弱い参照 |
| `ue.rs` の構造体(`HitResult`・`Vector2D` など) | USTRUCT(運べない型・エディタだけ・廃止の項目は出ない) |
| `Vec<T>` | TArray・TSet(TSet の順番は UE の中の並び) |
| `HashMap<K, V>` | TMap(キーは整数・bool・文字列・ハンドルだけ) |

型は UE 側のプロパティの型と照らす。合わない呼び出し・結び方は行わず、理由を LogMolt に出す

### クラスの定義

書き方の例は [最初のクラス](#最初のクラス)

- `uclass!` 1 つが、UE のクラス 1 つになる。パスは `/Script/MoltGame.<型の名前>`。UE 側の名前は PascalCase(`set_speed_from_bp` → `SetSpeedFromBp`)
- クラスは `game/src/lib.rs` の `sample::with_classes!(...)` に並べる。並べ忘れたクラスは UE に出ない(エラーは出ない)。見本を外すときは、この行を `molt::module!(...)` に替える。どちらも wasm に 1 つだけ書く
- 型の名前は wasm の中で重ならないこと(別のモジュールの同じ名前も重なる)。見本と同じ名前(Card・Wall など)を付けると、見本のアセットはそのクラスを親にする
- 1 つのクラスの中で、UE の名前にすると同じになる props・fns は書けない(`set_speed` と `set__speed`、`tick` と `Tick`。UE の名前は大文字と小文字を区別しない)
- 上の 2 つに当たる wasm は入らず、前の版が動き続ける。LogMolt に `shape could not be read: ...` と、重なった名前が出る
- props は `名前: 型 = 初期値;`。読むのは `self.名前().get()`、書くのは `self.名前().set(v)`。UE の本物のプロパティで、詳細パネルで編集でき、BP から見え、レベル・アセット・セーブに保存される。BP の右クリックのメニューで、そのクラスのピンから引くと Variables > Molt に Get・Set が出る(ほかの BP からも読み書きできる)。Rust のクラスを親にした BP では、My Blueprint の歯車 > Show Inherited Variables で変数の一覧にも出る。BP が使っている props を消すと、その BP は「property ... could not be found」のコンパイルエラーで止まる
- 初期値は構造体・配列・マップも書ける。ハンドルの props は初期値を書けず、いつも無い(None)から始まる
- ハンドルの props に入れている間、相手は GC で消えない
- 親のクラスと同じ名前の props は作られず、LogMolt に `hides a property of the parent class` が出る
- fns は `名前(引数: 型, ...) -> 戻り値の型;`。戻り値は 1 つで、参照で返す引数と enum の引数は書けない。引数は合わせて 32 マスまで(`Vec3`・`Rot` は 3、`Color` は 4、ほかは 1)

fns に下の名前と形で書いた関数は、UE のイベントから呼ばれる。ほかは、UE(BP のノード・タイマー・デリゲート)から呼べる関数になる。BP の右クリックのメニューに出て、保存するとすぐ増える・消える。UE の親のクラスの関数と同じ名前の fns は、親の関数の項目から呼ぶ

| 親 | UE から呼ばれる fns |
|---|---|
| Actor か ActorComponent の子(Pawn・Character・GameModeBase・StaticMeshActor など) | `begin_play()`、`tick(dt: f32)`、`end_play()` |
| `Hud` の子 | 上の 3 つと `draw_hud()`。キャンバスへの描画(`draw_text` など)は `draw_hud` の中でだけ効く |
| `UserWidget` | `build_widget()`、`construct()`、`tick(dt: f32)`、ドラッグ&ドロップの 3 つ |
| `GameInstanceSubsystem`・`WorldSubsystem`・`LocalPlayerSubsystem`・`EngineSubsystem` | `initialize()`、`deinitialize()`。GameInstance と World の物は `tick(dt: f32)`、World の物は `world_begin_play()` も([Subsystem とコマンド](#subsystem-とコマンド)) |

- 名前か形が表と違うと、ただの関数になり、イベントでは呼ばれない(エラーは出ない)
- `begin_play` などは、親の BP のイベント(ReceiveBeginPlay など)を上書きして受ける。表に無い BP のイベントも、UE の名前をスネークケースにした fns で受けられる(`receive_actor_begin_overlap(other: Option<Actor>)`)。自作の C++ のクラスに `BlueprintImplementableEvent` を足せば、それも受けられる
- `tick` を書いたクラスだけ Tick が回る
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
- Rust のクラスを親にした BP が BeginPlay などのイベントを自分で書くと、BP 同士の親子と同じく、Parent のノードで親を呼ばない限り Rust の関数は動かない。新しく作った BP には UE が Parent のノードを置く。呼んでいないと BP のコンパイルで警告が出る
- 親の分も動かしたいときは、子の関数から親の関数を呼ぶ。呼ばなければ親の分は動かない。親が Rust のクラスなら `Brute::begin_play(self.0)`、BP なら `blueprint_parent!` の型の `EnemyBase::begin_play(self.0)`(`begin_play`・`tick`・`end_play`・`draw_hud`)。Rust の親は、クラスの並びで子より先に書く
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
- BP が自分で作った関数とカスタムイベントは `bp_fn!` で呼ぶ。引数は BP の入力の順に値で、戻り値の型は `->` の後に書く。戻り値は BP の出力(複数なら出力の順の組)

```rust
let score = bp_fn!(self, "/Game/Enemies/BP_EnemyBase", "AddScore", (5, "boss".to_string()) -> i32); // Option<i32>
bp_fn!(self, "/Game/Enemies/BP_EnemyBase", "Flash", ());                                            // 呼べたかの bool
```

  - 相手が消えた・関数が無い・引数の数が合わないときは、呼ばずに `None` か `false`。理由は LogMolt に出る
  - 確かめるのは引数と戻り値の数だけ。型が違っても数が合えば呼ばれ、値が化ける。型は BP の関数に合わせる
  - 文字列は `String` で渡す

### UE の関数を呼ぶ

BP に公開された UE の関数を、Rust の関数として呼べる(`Molt/molt/src/ue.rs`。手では直さない)

```rust
let (found, hit) = KismetSystemLibrary::line_trace_single(*self, start, end, 0, false, &ignore, 0, false, Color::WHITE, Color::WHITE, 0.0);
ue_prop!(player, "/Script/Engine.PlayerController", "bShowMouseCursor", bool).set(true);
```

- 名前は snake_case で、先頭の `K2_` は取れる。文字列は `&str`、配列は `&[T]`、構造体は `&T`、enum は `i32` で渡す
- 参照で返す引数は戻り値に入る(戻り値、参照で返す引数の順の組)。戻り値の無い関数は、呼べたかどうかの bool が返る
- 関数が無くプロパティでしか触れない設定は `ue_prop!`。クラスのパスは、引数で受けた物など、呼ぶたびに違ってよい
- BP で中身を差し替えられる C++ の関数(BlueprintNativeEvent)は、呼んだ物の BP・Rust の差し替えが動く(UE が C++ から呼ぶときと同じ)
- ソフト参照・インターフェース・デリゲートを引数に取る関数などは出ない。理由は `Molt/molt/ue_skipped.txt`
- 呼べるクラスは、プロジェクト設定の Binding Classes の物。既定の `*` は、エンジン・有効なプラグイン・ゲームのモジュールの、パッケージ版にもあるクラスの全部(エディタ専用のクラスは入らない)
- 自分の C++ に UCLASS を足した・プラグインを足した・エンジンを上げたときは、コンソールで `molt.GenBindings` を流してから `.rs` を保存する。C++ のビルドは要らない。`ue.rs` が変わった直後の 1 回だけ、cargo に 1〜2 分かかる
- 一覧で絞るときは `*` を消し、`/Script/Engine.KismetMathLibrary` の形で並べる

作る・探す入口

| 入口 | すること |
|---|---|
| `spawn::<T>(ctx, 位置)` / `spawn_class::<T>(ctx, "クラスのパス", 位置)` | `uclass!` のクラス / UE のクラスを置く |
| `actor.add_component::<T>("名前")` | コンポーネントを足す。そのままでは置けない型(`PrimitiveComponent` など UE の抽象クラス)は足さずに None |
| `create_widget::<T>(ctx)` / `create_widget_of::<T>(ctx, "クラスのパス")` | UserWidget を作る |
| `new_object::<T>(持ち主)` / `new_object_of::<T>(持ち主, "クラスのパス")` | Object を親にしたクラスの実物を作る。持ち主が消えると一緒に消える |
| `load::<T>("パス")` / `exists("パス")` | 読む(無ければ None と Error 1 行)/ 読み込まずに有無だけを見る |
| `class_of::<T>()` | `uclass!` のクラスそのもの。TSubclassOf を受け取る関数に渡す |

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

`ue.rs` の関数はリフレクションを通るので、専用の口の 2 倍ほどかかる(パッケージ版で 1 回 約 70 ナノ秒。関数の中身は別)。tick で何度も呼ぶ物と、BP に出ていない C++ の関数は、専用の口で直に呼ぶ。C++ と Rust に同じ名前と型を 1 行ずつ書く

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
```

- どちらも関数の名前で結ぶので、wasm を差し替えても残る。戻り値は、結べたかどうか
- タイマーが呼ぶのは、自分の fns にある、引数も戻り値も無い関数。あると掛けずに false が返り、LogMolt に `set_timer failed ...` が出る。同じ関数に掛け直すと、前の分は消える
- デリゲートが呼ぶのは、fns にあり、引数がデリゲートと同じ並び・同じ型の関数。合わなければ結ばず、LogMolt に `bind failed: デリゲート -> 関数: 理由` が出る
- 同じ組を 2 回結んでも、呼ばれるのは 1 回
- enum・uint8 の引数を持つデリゲートは結べない
- 結んだデリゲートを外す口は無い(相手か受ける物が消えると外れる)。止めたい間は、受ける関数の頭で props の印を見て戻る。ボタンなら `set_is_enabled(false)` で押せなくできる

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
            self.died(100); // 結んだ相手を全部呼ぶ(Broadcast)
        }
    }
}
```

- `events` の 1 行が、BP の Event Dispatchers と同じ物(Died)になる。BP の右クリックのメニューで、そのクラスのピンから引くと Bind Event to Died・Assign Died・Call Died・Unbind が出る。レベルに置いた物は、レベルブループリントの Add Event for <置いた物の名前> にも出る
- Rust から知らせるのは、イベントと同じ名前の関数。結んだ相手が無くても true、self が消えていれば false
- Rust で受けるのは `bind`(`other.bind("Died", *self, "on_enemy_died")`)。決まりは上のタイマーとデリゲートと同じ
- 引数の型は fns と同じ。戻り値は無い
- 差し替えで形が変わっても、BP と Rust で結んだ物は残る。events から消したイベントの分は外れる
- 書く場所は `fns` の後、`commands` の前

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
- 押された瞬間のイベントは無い。前のフレームの値を props に置いて比べる
- UserWidget のキー・マウスの移動・ホバーのイベントと、入力のアクションに結ぶ口は無い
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

- `spawn_task(持ち主, async ...)`、`delay(秒).await`、`next_frame().await`。取り消す口は無く、持ち主が消えた処理は捨てられる
- 差し替えと、Rust が止まった後の作り直しで全部消える(消えた数が Warning で出る)。その後に `begin_play` は呼び直されないので、消えると困る処理は、きっかけ(イベントやタイマー)のたびに始める
- 時計はアプリの時間。ゲームの一時停止では止まらない

| マクロ | すること |
|---|---|
| `log!` / `warn!` / `error!` | LogMolt へ 1 行。書いた場所(ファイル:行)が付く |
| `watch!(物, "名前", 値)` | 画面の決まった行に出し続ける。呼ぶのをやめると灰色で 5 秒残ってから消える。遊びを止めている間は消えない |
| `watch!(式)` | 同じ。名前は式の文字と書いた場所(ファイル:行)になる |
| `changed!(物, "名前", 値)` | 値が変わったときだけログへ出す |
| `trace!(式)` | 「式 = 値」をログへ出し、値をそのまま返す |

計測は、コンソールで `molt.Profile 1`(やめるのは `0`)。関数ごとに「Rust の中の時間」と「Rust から呼んだ UE の関数の時間」が出る。`molt.Profile dump` で、表をログと `Saved/Profiling/Molt` の CSV に書く。起動の引数 `-MltProfile` なら、終了時に表を書く(パッケージ版でも同じ。Shipping の CSV は `%LOCALAPPDATA%\<プロジェクト名>\Saved\Profiling\Molt`)。関数の中を分けて計るときは `molt::scope!("名前");`(何万回も回る内側のループには書かない)

`Molt` フォルダーで `cargo test` を流すと、UE なしでゲームのロジックをテストできる。molt ごとコンパイルするので、`ue.rs` が変わった直後は 1〜2 分かかる。UE に触らないルール(計算・判定・面のデータ)は、molt に頼らない別のクレートに分けて `cargo test -p 名前` で流すと、待たずに済む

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

### スクリプトや AI から動かす

エディタの画面を見ずに「書き換える → 待つ → 結果を読む」を回すための口。ファイルはプロジェクトの `Saved/Molt` に書く

| 口 | 中身 |
|---|---|
| `LastReload.json` | ビルドと差し替えのたびに書く。`seq` が進み、`result` が `building` から `reloaded`・`build_failed`・`apply_failed`・`tool_missing` に変わったら 1 回分が終わり。`diagnostics` に cargo のエラーと警告(`location` はファイル:行:列)、`reinstanced` に置き直したクラス |
| `molt.Dump` | `State.json` に、Rust のクラス(親・親の種類・fns・props・events・options)と、それを継いだ BP(コンパイルの状態)を書く |
| `molt.Test.PIEStart`・`molt.Test.PIEEnd` | PIE を新しい窓で始める・終える。ログに `molt.Test: PIE started` / `ended` |
| `molt.Test.Compile <BP のパス>` | BP をコンパイルし直す。ログに `molt.Test: compiled <パス> status=<状態>` |
| `molt.Test.Options <置いた物の名前> <props の UE の名前>` | 詳細パネルが出す一覧を、同じ作り方で作ってログに出す。`molt.Test: options <名前> = a,b,c` |

### 設定

| 場所 | 項目 | 既定 | 中身 |
|---|---|---|---|
| プロジェクト設定 | Enabled | オン | オフにすると wasm を読まず、Rust のクラスも作らない。オフのままレベルを開くと、置いてある Rust のクラスの物はレベルから消える。そのまま保存しない |
| | Workspace | `Molt` | Cargo.toml のあるフォルダー。そこに Cargo.toml が無ければ、起動時にプラグインの雛形が写される。Cargo.toml を自分で先に置くと何も写されず、molt・sample も来ない |
| | Package | `game` | wasm にするパッケージ。wasm と形の控えの名前になる |
| | Shared Wasm Dir | `Molt` | 全員で使う wasm の置き場。変えるとパッケージに入らないので、変えない |
| | Call Time Limit Seconds | 5 | Rust の 1 回の呼び出しを止める秒数。0 で止めない |
| | Binding Classes | `*`(全クラス) | `ue.rs` に書き出す UE のクラス。絞ると、`ue.rs` が変わった直後と初回のコンパイルが短くなる |
| エディタの環境設定(人ごと) | Build On Save | オン | 保存で自動ビルド |
| | Build Delay Seconds | 0.1 | 保存が止んでから待つ秒数 |
| | Build On Startup | オン | 起動時に 1 回ビルド |

どちらも Plugins → Molt にある。2 つのビルドをオフにしても、`Molt` に置いてある wasm でそのまま動く。Rust を入れていない人はこの形で使う(書き換えはできない)

### 未対応

作っていない物

- Win64 以外のプラットフォーム。家庭用ゲーム機も含む(パッケージは JIT を使わない形にしてあるが、対象にしていない)
- エンジンの側(`Engine/Plugins/Marketplace`)に入れる置き方。プロジェクトの `Plugins` に入れる
- UserWidget の子(CommonUI の部品など)を親にした Rust のクラス
- レプリケーション・RPC
- マップのキーに小数・構造体。fns の enum の引数と、参照で返す引数
- enum・uint8 の引数を持つデリゲート。結んだデリゲートを外す口
- Rust で構造体・UENUM を UE に作ること。props と fns で使えるのは `ue.rs` にある UE の構造体。一覧から選ぶ値は [一覧から選ぶ props](#一覧から選ぶ-props) の `options_enum!` で書く(UE には文字列で見える)。UENUM や構造体が要るときは C++ で作る
- UserWidget のキー・マウスの移動・ホバーのイベント
- WBP を親にした Rust のクラス
- async を取り消す口。async の時計をゲームの一時停止で止めること
- パッケージ版での wasm の差し替え
- Anim Blueprint・Control Rig のコンパイルでの、エンジンの ensure を避ける作り。親がネイティブの Rust のクラスを使う BP がそれらに頼っていると、そのコンパイルで ensure がログに 1 回出る(動きは変わらない)

## 5. ビルドと配布

### 成果物の関係

![ソースと生成物](figures/build-artifacts.svg)

| 生成物 | いつ作られるか | 置き場 | 版管理 |
|---|---|---|---|
| `ue.rs`・`ue_skipped.txt` | `molt.GenBindings` を流したとき。自動では流れない | `Molt/molt` | 入れる |
| cargo の出力 | `.rs`・`Cargo.toml` の保存、エディタの起動時、`molt.Build` | `Molt/target` | 入れない |
| 全員で使う wasm、形の控え | 差し替えが通ったとき | `Molt/game.wasm`・`game.shape` | 入れる |
| 出荷用の wasm | `molt.BuildRelease`、パッケージのクックの頭 | `Molt/game.release.wasm` | 入れる |
| パッケージに組み込む C | パッケージの C++ のビルドの前(uplugin の PreBuildSteps が `Tools/MakeW2C.py` を流す) | `Intermediate/MoltW2C` | 入れない |
| プラグインの DLL | プロジェクトのビルド | プラグインの `Binaries` | |

- Binding Classes を変えたら、書き出してからビルドする(別の段)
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
| wasm | `game.wasm` を起動時に読み、その後は保存で差し替わる。`-game` も同じ | EXE に組み込んだ物。ファイルの wasm も形の控えも読まない |
| 長すぎる呼び出し | 既定 5 秒で止める | 止めない |
| 行で止める | PIE で使える | 無い |
| 部品の名前の契約の照合 | WBP のコンパイル時と、差し替え時 | しない |
| `ue.rs` の書き出し、点検 | 使える | 無い |
| ログ | LogMolt に出る | Development は出る。Shipping は出ない |
| 起動の引数 `?game=` | 効く | Development は効く。Shipping では効かない |
| セーブの場所 | プロジェクトの `Saved/SaveGames` | Development はステージ先の `Saved`、Shipping は `%LOCALAPPDATA%\<プロジェクト名>\Saved` |
| メッシュの当たり判定 | メッシュのコンパイルが終わるまで無い(最初の数フレーム) | 最初からある |

Shipping で動きを外から確かめたいときは、ログの代わりにセーブファイルなどの印を残す(Shape Rush の `-MltDemo` がこの形)

### パッケージの手順

UE のふつうの手順に、下の 1 が加わる。別に入れる物は無い(wasm2c は最初のパッケージのときに、同梱した wabt のソースから MSVC で作る(1 分ほど)。Python は UE に入っている物を使う)

1. 文字のパスで読む WBP と BP があれば、そのフォルダーを「常にクックするフォルダー」に入れる。見本を入れるなら `/Molt/ShapeRush`・`/Molt/UIPlayground`・`/Molt/ClassGallery`
2. パッケージする

```txt
<エンジン>\Engine\Build\BatchFiles\RunUAT.bat BuildCookRun -project=<.uproject> -noP4 -platform=Win64 -clientconfig=Development -build -cook -stage -pak -stagingdirectory=<出力先>
```

パッケージのビルドの中で起きること。行はパッケージの出力(UAT のログ)に `Molt:` と `wasm2c:` で出る

- C++ のビルドの前に、プラグインの PreBuildSteps が `cargo build --release` を流し、できた wasm を `wasm2c` で C にする(`Intermediate/MoltW2C`)。C++ のビルドがそれを EXE に組み込む
- Rust の無い機械と、cargo が通らないときは、版管理に入っている `Molt/game.release.wasm` を C にする(Warning が出る)。それも無ければビルドが止まる。`game.release.wasm` はエディタのコンソールの `molt.BuildRelease` とクックの頭で作られる
- Rust のワークスペース(`Molt/Cargo.toml`)が無いプロジェクトでは何もしない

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
- ライセンスの表記は [README](../README.md) の「ライセンス」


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

### 動いている途中で止まる

| 起きたこと | LogMolt の行 | すること |
|---|---|---|
| Rust が panic した | `panic: ...`(場所つき)と `rust stopped and will be restarted next frame` | panic の場所を直す |
| 重い処理・無限ループ | `rust stopped ...`(時間切れ) | ループを直す。重い初期化なら Call Time Limit Seconds を伸ばす。Rust から呼んだ UE の処理(大きなアセットの `load` など)の時間も数える |
| async が途中で消えた | `N async task(s) were running in the previous wasm and are gone` | 差し替えでは必ず消える。きっかけのたびに始める作りにする |
| 置き直しでタイマー・デリゲートが消えた | `timer X on Y was dropped by the reload: ...`、`binding X -> Y was dropped by the reload: ...` | fns からその関数を外したため。要るなら戻す |

### 呼んでも何も起きない

消えた物・無い関数を呼んでも落ちず、理由が LogMolt に 1 行出る。直し方が行から読めない物だけ挙げる

| LogMolt の行 | 原因 |
|---|---|
| `function was not found: クラス::関数`、`the Rust wrapper does not match the function ...` | `ue.rs` が今のエンジンと合っていない。`molt.GenBindings` で書き出し直す |
| `object was not found: パス` | `load` のパスが違う。コンテンツブラウザで見える場所と名前を `/Game/Folder/Name` の形で書く。プラグインの中の物は `/プラグイン名/Folder/Name` |
| `set_timer failed (... or it takes arguments)` | 関数が fns に無いか、引数か戻り値がある。タイマーに掛けるのは `名前();` の形の関数だけ |
| `add_component failed (... or the class is abstract)`、`new_widget failed ...` | そのままでは置けない型(UE の抽象クラス)を渡した。置ける子の型にする。`new_widget` は、同じ名前で別の型の部品がもうあるときも出る |

### UMG で起きること

| 起きたこと | すること |
|---|---|
| WBP がコンパイルエラーになる、LogMolt に WBP のパスつきの Error が出る、部品を触っても何も起きない | Rust の `widgets` に書いた名前と型の部品を WBP に置く。無くてよい部品は `Option<T>` にする |
| パッケージ版で WBP が出ない | 文字のパスで読む WBP を「常にクックするフォルダー」に入れる |
| キーが効かない | ゲームの画面を 1 回クリックする(UE の仕様) |
| ドラッグが始まらない・放しても何も起きない | fns の名前と形を見る([ドラッグとドロップを書く](#ドラッグとドロップを書く))。エラーは出ない |
| イベントが 2 回来る | 同じ処理を別の関数からも結んでいないかを見る |
