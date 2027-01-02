# Molt Guide

Version: 0.4.1 (UE 5.9, Win64, Wasmtime 51.0.0, wabt 1.0.38)

[1. What it does](#1-what-it-does) / [2. Getting started](#2-getting-started) / [3. Building UI](#3-building-ui) / [4. How it works](#4-how-it-works) / [5. Building and shipping](#5-building-and-shipping) / [Appendix: Find by task](#appendix-find-by-task) / [Appendix: Troubleshooting](#appendix-troubleshooting)

## 1. What it does

Write UE gameplay classes in Rust, compile them to WebAssembly (wasm), and swap them in without restarting the editor.

| Selling point | Details |
|---|---|
| Changes right after saving | Saving a `.rs` file builds it automatically. If the build passes, the behavior changes from the next frame. Changing only the body takes about 0.3 seconds. Changing the shape, such as adding props, takes about 0.6 seconds (sample scale). Same in PIE |
| No C++ compile for each change | Only Rust is edited. Neither C++ builds nor Live Coding are used |
| Does not crash | If Rust panics, it stops inside the wasm and the editor does not crash. A broken wasm is not loaded, and the previous version keeps running. Values coming from Rust (names, classes, object numbers) are checked before they are passed to UE. If a check fails, the call is skipped and the reason is logged |
| Real UE classes | Can be placed in a level, used as the parent of a Blueprint and a WBP, and edited in the Details panel |
| Can be shipped | Packaging converts the wasm to C and embeds it in the EXE (wasm2c). No machine code is generated at runtime. Works in Development and Shipping packaged builds (Win64) |
| Kept separate | Rust code goes into one plugin wasm and does not mix into the project's C++ |
| Self-contained | The Rust side does not depend on external crates. The only bundled third-party item is Wasmtime (used in the editor). Packaged builds include the wabt wasm2c runtime (wasm2c is built from the bundled wabt source) |
| Easy to check | Automatic checks that go through the real host (`Tools/SelfTest.ps1`), plus per-function timing |

The target is UE 5.9 (checked with the installed 5.9.0), Win64, and C++ projects. Install Rust with rustup, and run `rustup target add wasm32-unknown-unknown`

| What you want to do | Status |
|---|---|
| Write actors, GameMode, HUD, UserWidget, and save data in Rust | Verified |
| Collision, traces, timers, async | Verified |
| Build the UI look in a WBP, and handle button, checkbox, and slider input in Rust | Verified |
| Move cards and other items by drag and drop | Verified (including Shipping) |
| Write classes with UE classes as parents (Object, Actor, ActorComponent, Pawn, Character, PlayerController, GameModeBase, HUD, SaveGame, StaticMeshActor) | Verified (Class Gallery sample and the self test) |
| Create a BP with a Rust class as the parent | Verified (same as above) |
| Create a Rust class with an existing BP as the parent | Verified (same as above) |

Items not built are listed in [Not supported](#not-supported)

### Main limitations

- The plugin reads one wasm file. All classes are in it
- Any UE class or BP that a BP can inherit from can be a parent (your own C++ classes too, if they are `Blueprintable`). Among UserWidget classes, only UserWidget itself
- State can only be stored in props. Rust types cannot have fields. `static` starts from scratch every time the code is swapped
- Rust is called only from the game thread. A single call is stopped if it takes longer than 5 seconds (default). Time spent in UE calls made from Rust is also counted
- Runtime speed does not reach C++. Actors that tick take about 1.7 to 2.3 times as long as C++, about the same as BP (measured in a Shipping packaged build). Each UE call adds a fixed cost (about 5 nanoseconds per call in a Shipping packaged build, about 5 times C++). When many objects move the same way, [run them all from one place](#moving-many-objects). Inside the editor, and in packaged builds for UE functions that take structs or arrays, the fixed cost is larger, so make the ones called often in tick use a [dedicated entry point](#calling-c-functions-directly)
- Rust runs on one thread, the game thread. Threads and SIMD instructions are not available
- Packaged builds (Development and Shipping) run the wasm embedded in the EXE. Hot swap, stopping on a line, and stopping long calls are not available
- The plugin does not ship wasm. Rust is needed to build the first wasm

### Architecture

![Architecture](figures/architecture.svg)

Arrows point from the side that uses something to the side that is used. The two thick lines are the boundary between UE and Rust. Packaged builds include only MoltVM and MoltCore. The wasm is converted to C and built into MoltVM (wasmtime.dll is not included). MoltEd (save watching, swapping, tools) and MoltBP (nodes that show Rust fns in the BP menu) exist only in the editor and the editor's `-game`

## 2. Getting started

### Installation

The steps from a clean Windows PC to running Rust classes. Go from the top

| Who | Steps |
|---|---|
| The first person to add Molt to the project | All of 1 to 7 |
| Someone joining a project that has Molt, who writes Rust | 1 to 3, the build in 5, 6, 7 |
| People who do not write Rust, and machines that only package | 1, 2, the build in 5, 6, 7 (they run on the checked-in wasm) |

**1. Install Unreal Engine**

- Install the Epic Games Launcher, then install the same engine version as the project from "Unreal Engine" > "Library"

**2. Install Visual Studio**

- In the Visual Studio Installer, check the workloads "Desktop development with C++" and "Game development with C++", and install
- This is the same as for any UE C++ project. Skip it if it is already installed

**3. Install Rust (only people who write Rust)**

1. Download `rustup-init.exe` from <https://rustup.rs> and run it. Press Enter (the default) at the prompts
2. Open a new PowerShell and add the wasm target

```powershell
rustup target add wasm32-unknown-unknown
```

3. Check that it is installed. The first prints a version number, the second a list that includes `wasm32-unknown-unknown`

```powershell
cargo --version
```

```powershell
rustup target list --installed
```

- After installing, close and reopen the editor and the Epic Games Launcher (the location of Rust is read only at startup)

**4. Make it a C++ project (BP-only projects only)**

- In the editor, add one class with "Tools" > "New C++ Class". If the project folder has a `Source` folder, it is already a C++ project, so skip this

**5. Place the plugin and build**

1. Create a `Plugins` folder in the project folder (where the `.uproject` is) and put the whole `Molt` folder in it, so that `<Project>/Plugins/Molt/Molt.uplugin` exists
2. Right-click the `.uproject`, choose "Generate Visual Studio project files", and open the `.sln` in Visual Studio
3. Set the configuration to `Development Editor` and build

- The plugin is enabled by default. Pointing to another folder with `AdditionalPluginDirectories` leaves it out of the package
- Double-clicking the `.uproject` and answering "Yes" to the rebuild prompt does the same

**6. Open the editor**

- A `Molt` folder is created under the project, and cargo builds `Molt/game.wasm` (1 to 2 minutes the first time, about 1 second after that). The progress shows at the bottom right
- A machine without Rust builds nothing and loads the checked-in `Molt/game.wasm`

**7. Check that it runs**

- Open "Window" > "Output Log" and filter by `LogMolt`. A machine with Rust shows `LogMolt: loaded at startup`
- If it does not appear, see [Stuck at installation](#stuck-at-installation)

The `Molt` folder holds all the Rust for this project (the plugin itself is not rewritten)

| Item | What it is | Version control |
|---|---|---|
| `Cargo.toml`, `game` | The workspace, and the crate where you write your classes | Check in |
| `sample`, `molt` | Samples and the Rust-side entry point. Overwritten when the plugin is upgraded | Check in. Do not edit |
| `game.wasm`, `game.shape` | The wasm everyone uses and the [shape file](#shape-files) | Check in |
| `game.release.wasm`, `game.shipping.wasm`, `game.release.hash` | The shipping wasm (a separate one for Shipping) and the fingerprint of its sources ([Packaging steps](#packaging-steps)) | Check in |
| `target` | cargo output | Do not check in |

A project that also edits the plugin's Rust (`molt`) can read the plugin's copy directly instead of copying it

- In `Molt/molt/Cargo.toml`, write `path = "../../Plugins/Molt/Rust/molt/src/lib.rs"` under `[lib]`, and delete `Molt/.molt-plugin-version`
- Keep only `src/ue.rs` and `ue_skipped.txt` in `Molt/molt` (they are exported for this project). Saving a `.rs` on the plugin side swaps the code in the same way
- Use this only when the plugin is in the project's `Plugins` folder (a plugin installed on the engine side has a different path on each machine)

The sample source is in `Molt/sample/src`. The levels and WBPs are in the plugin's Content (visible with "Show Plugin Content")

| Sample | Source | GameMode | Level |
|---|---|---|---|
| Shape Rush (one full game) | `arena.rs` | `ArenaMode` | `/Molt/ShapeRush/L_ShapeRush` |
| UI Playground (UMG events) | `playground.rs` | `PlaygroundMode` | `/Molt/UIPlayground/L_UIPlayground` |
| Class Gallery (classes that can be a parent) | `gallery.rs`, `blueprint_parent.rs` | `BP_GalleryMode` | `/Molt/ClassGallery/L_ClassGallery` |

In the commands below, `UnrealEditor.exe` is in the engine's `Engine\Binaries\Win64`, and `<.uproject>` is the full path of the project file. Close the editor before running them

### Shape Rush

A top-down arena. Move the ball to collect cones, and avoid the cubes that chase you

```txt
UnrealEditor.exe <.uproject> /Engine/Maps/Entry?game=/Script/MoltGame.ArenaMode -game -windowed -ResX=1280 -ResY=720
```

Open a level with GameMode set to `ArenaMode` (the bundled `L_ShapeRush`), or set the project's default GameMode to `ArenaMode`. Either works

Move with WASD or the arrow keys. After you are caught, press R to retry. Keyboard input reaches the game after you click the game screen once (UE behavior)

![Shape Rush screen](figures/designer-02-shaperush.png)

| No. | On screen | What happens |
|---|---|---|
| 1 | Ball (you) | Moves with the keys, stops at walls |
| 2 | Cone | Touching it adds 1 to SCORE. Log: `coin taken: score N` |
| 3 | Cube (enemy) | Touching it ends the game with GAME OVER. If it is the top score, BEST changes and is saved. Log: `game over: score N best N` |
| 5 | Score row (UMG) | SCORE, BEST, TIME |
| 6 | Controls text and GAME OVER | Text drawn directly on the screen by HUD |

- Touching a cylinder (not shown on this screen) removes nearby enemies
- Pressing R resets the score to 0. Log: `restarted`
- The light blue row at the top left is the debug display for the Conveyor placed in the same level

If you add the launch argument `-MltDemo`, the game plays itself and closes after 2 rounds. When it passes, the log shows `demo: finished, quitting`, and save files with each round's score in the name (`ShapeRushDemo_round1_score...`) remain. Shipping builds show no log, so check these files instead

### UI Playground

```txt
UnrealEditor.exe <.uproject> /Engine/Maps/Entry?game=/Script/MoltGame.PlaygroundMode -game -windowed -ResX=1280 -ResY=720 -log
```

`-log` opens the log window. For the names of the widgets on screen, see the diagram in [Screens and widgets](#screens-and-widgets)

| Step | Action | Log line (follows `ui event:`) | Screen |
|---|---|---|---|
| 1 | Press Click me once | `click total=1` | `Clicks: 1` |
| 2 | Press the checkbox once | `toggle checked=true events=1` | `Checked: ON` |
| 3 | Drag the slider thumb | Several `value <value> events=N` lines | `Value:` changes |
| 4 | Grab the card and release it over empty space | `drag start starts=1`, `drag cancelled cancels=1 card_in_zone=false` | The card returns to its original place |
| 5 | Grab the card, then press Esc while carrying it | `drag start`, `drag cancelled` | The card returns to its original place |
| 6 | Release the card on the drop zone (DROP HERE) | `drag start`, `drop accepted accepted=1 placed=true` | The card moves to the center of the drop zone |
| 7 | Grab the card in the drop zone and release it on an empty spot in the zone | `drag start`, `drop rejected (the zone is full) rejected=1`, `drag cancelled ... card_in_zone=true` | The card stays in the drop zone |
| 8 | Press Remove and add again | `readd requested` | The same screen is removed and added again |
| 9 | Press Create a new widget | `rebuild requested` | Switches to a new screen (`Widget #2`) |
| 10 | Press Click me once more | `click total=2` | Increases by only 1 |

- Each action outputs one line (the slider outputs lines while it moves). After steps 8 and 9, the counted value and the card position are kept
- The slider value did not change when I clicked once on the track. Drag the thumb
- If the screen is empty and the log shows the Error `UI Playground needs /Molt/UIPlayground/WBP_Playground...`, the WBP is missing. Reinstall `Content/UIPlayground` from the plugin, using the distributed copy

### Class Gallery

Lines up the classes that can be parents, one at a time, so you can see each one running

```txt
UnrealEditor.exe <.uproject> /Molt/ClassGallery/L_ClassGallery -game -windowed -ResX=1280 -ResY=720 -log
```

Eleven platforms line up horizontally. Each platform is one item. When that item's class runs, the platform turns green (gray = not yet, red = did not run after 6 seconds). The shape on each platform is moved by that item's class itself

| Item | What it checks |
|---|---|
| Object, ActorComponent, Pawn, Character, PlayerController, Actor, GameModeBase, HUD, SaveGame | A Rust class with that UE class as its parent can be created and receives events (SaveGame: the value written and read back matches) |
| BlueprintChild | A BP made with a Rust class as its parent (`BP_GalleryProp`). Holds the defaults changed in the BP and the components added in the BP, and calls Rust fns from the BP BeginPlay graph |
| BlueprintParent | A Rust class with a BP (`BP_GalleryParent`) as its parent (`GalleryHeir`). The Rust `begin_play` runs after the BP components and BeginPlay |

- The log shows `GALLERY <name> ok` for each item, and finally `GALLERY summary ok=11/11 missing=-`. The same line is also saved in the save slot `ClassGallery`. Shipping builds show no log, so check this file instead
- If you add the launch argument `-GalleryRun`, the app closes itself after it shows the results
- Checked in the editor executable (`-game`), and in Development and Shipping packaged builds embedded with wasm2c (12/7 (Mon)). HUD only runs when it draws the screen, so when started with `-nullrhi`, the HUD items do not turn green

### Your first class

1. Open `Molt/game/src/lib.rs` and add the code below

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

2. Inside the parentheses of `sample::with_classes!();` at the end of the same file, add `Spinner` and save (`sample::with_classes!(Spinner);`). `Molt: reloaded in ... ms` appears at the bottom right. If the build fails, `build failed, the previous code keeps running` appears, and the location is shown on the `cargo:` line in the Output Log
3. Place `Spinner` in the level and start PIE. The cube rotates
4. While PIE is running, change the `rot.yaw += ...` expression or the initial value of `speed`, and save. The behavior changes without stopping

## 3. Building UI

The look of the UI is built in WBP, and Rust looks up widgets by name and fills them in. Molt only decides two things: the parent class, and the widget names and types. Position, size, color, font, images, and decoration widgets can be freely changed in WBP. What happens when pressed, how things are counted, and the text shown on screen are on the Rust side

The example is the UI Playground (`/Molt/UIPlayground/WBP_Playground`, Rust is `Molt/sample/src/playground.rs`)

### Screens and widgets

![UI Playground screen and widgets](figures/designer-01-screen.png)

| No. | Name in WBP | Type | What Rust does |
|---|---|---|---|
| 1 | `ClickButton` | Button | Adds 1 to the count when pressed |
| 2 | `ClickCount` | TextBlock | Shows `Clicks: N` |
| 3 | `Toggle` | CheckBox | Receives the toggle change |
| 4 | `ToggleState` | TextBlock | Shows `Checked: ON / OFF` and the count |
| 5 | `ValueSlider` | Slider | Receives the value |
| 6 | `ValueState` | TextBlock | Shows `Value: 0.00` and the count |
| 7 | `DropZone` | DropZone (Rust UserWidget) | Accepts or rejects cards |
| 8 | `Card` | Card (Rust UserWidget) | Can be grabbed and carried |
| 9 | `DragState` | TextBlock | Shows the card's location and count |
| 10 | `ReaddButton` | Button | Removes this screen and shows it again |
| 11 | `RebuildButton` | Button | Rebuilds the screen |
| 12 | `WidgetState` | TextBlock | Shows which screen number this is |
| 13 | `Backdrop`, `Title`, `Subtitle`, `TrayArea`, `TrayLabel` | Image, TextBlock | Does nothing (decoration) |

- 1 to 12 are required. Do not change or delete their names and types. Changing them causes a compile error in the WBP
- The text inside the buttons (`ClickButtonText`, `ReaddButtonText`, `RebuildButtonText`) is decoration and can be freely changed
- The outer `Fit` → `DesignSize` → `Design` (Canvas) is a frame that scales the 1280×720 layout to fit the screen. All widgets are inside `Design`
- The colors and text inside `Card` and `DropZone` are on the Rust side. In WBP, only set their position and size

### WBP settings

- Before opening, the Output Log should show `LogMolt: loaded at startup`. If `the shared wasm could not be loaded` appears, do not save the WBP when you open it (you will lose the parent class)
- Keep the Parent class as `Playground`. If it differs, Rust does nothing
- WBP has no settings for binding events. Rust finds widgets by name and binds them, so the Events and Graph in Details can stay empty
- After editing, press Compile. Missing widgets or type mismatches appear as errors starting with `Molt:`
- The item names in this section are the names shown in the English editor. They have not been checked against the actual screen in this version

### What you can change and what to keep

| Widget | Items you can change (Details panel) | Items not to touch |
|---|---|---|
| All widgets | Slot Position and Size, Render Transform, Render Opacity, stacking order | Name (the 12 required) |
| TextBlock | Color and Opacity, Font, Justification. Text too for decoration text | |
| Button | Style, and the Text and color of the TextBlock inside | Events: On Clicked |
| CheckBox | Style | Events: On Check State Changed |
| Slider | Style, Slider Bar Color, Slider Handle Color | Events: On Value Changed |
| Image | Brush, Color and Opacity | |
| Card / DropZone | Slot Position and Size | Appearance inside |

- The TextBlocks that Rust fills in (numbers 2, 4, 6, 9, 12) are replaced with Rust's text as soon as the app starts, whatever you write in WBP's Text. Color, font, and position stay as set in WBP
- When you place decoration over a required widget, set the decoration's Visibility to Not Hit-Testable. If it still receives input, the button below cannot be pressed
- Changing a Slider's Min Value, Max Value, or Step Size changes the value Rust receives
- In the hierarchy, put `Card` below (after) `DropZone`. If reversed, a card dropped into the drop zone will be hidden behind it
- Counting, the text content (the form such as `Clicks: 3`), acceptance rules, card colors and text, adding widgets to add behavior, and keyboard operation cannot be changed by WBP alone. Change them in Rust

After editing, check by touching the items in the order of the [UI Playground](#ui-playground) table. Checking in WBP after changing the look has not been done

| What happens | Cause | Fix |
|---|---|---|
| Compile error `Molt: ...` | A required widget's name or type is wrong, or it was deleted | Match names and types to the table above |
| Pressing a button adds no row | Decoration placed on top is receiving the mouse | Set the decoration's Visibility to Not Hit-Testable |
| Card cannot be grabbed | Another widget overlaps `Card` | Fix the stacking order |
| Releasing onto the drop zone gives `drag cancelled` | `DropZone` is hidden under another widget, or the release point is outside the drop zone | Fix the stacking order and position |

### The widget name and type contract

On the Rust side, list the widgets you need in `widgets` (between props and fns) of the class that derives from `UserWidget`. Same idea as BindWidget / BindWidgetOptional in UE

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
// Usage: self.score_text().set_text("12");  if let Some(hint) = self.hint() { ... }
```

- The Rust `score_text` and the WBP widget named `ScoreText` are a pair. The type must be the written class or its child
- If a widget is missing from WBP, it is an error. Only widgets written as `Option<T>` may be absent. If the type differs, both are errors
- Types you can write are the UMG classes in `ue.rs`, and UserWidgets made with `uclass!` (a Rust UserWidget can be placed inside a WBP as a widget)
- Checking happens when the WBP compiles (compile error), and when the wasm is swapped (it checks the loaded WBPs and logs an Error to LogMolt). Packaged builds do not check
- Calling a function on a handle to a missing widget does nothing and logs nothing

### Making your own WBP

1. In Rust, write a class that derives from `UserWidget` and save it (`ScoreBoard` above)
2. In the editor, create a Widget Blueprint and select that Rust class as the Parent class
3. Place widgets with the names and types listed in `widgets`, then compile
4. Create and show it from Rust

```rust
if let Some(board) = create_widget_of::<ScoreBoard>(*self, "/Game/UI/WBP_ScoreBoard") {
    board.add_to_viewport(0);
}
```

UE calls the functions written in fns with these names

| fns | When |
|---|---|
| `construct()` | Once each time the screen appears |
| `tick(dt: f32)` | Every frame while the screen is showing |
| `build_widget()` | Once, only when created with `create_widget::<T>(ctx)` without a WBP. Builds the widget tree in Rust |

In `build_widget`, create a widget with `self.new_widget::<TextBlock>("ScoreText")` and make it the root of the tree with `self.set_root(widget)`. A `uclass!` UserWidget can also be made into a widget this way, and drag and drop between those widgets works too. If the same name is used for a widget of a different type, or for a type that cannot be placed as-is (such as `PanelWidget`, an abstract UE class), nothing is created and None is returned

WBPs read by path as text are not cooked automatically ([Packaging steps](#packaging-steps))

### Standard UMG events

Bind Rust functions to widget delegates with `bind`. Do the binding inside `construct`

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

- Function arguments must be written in the same order and with the same types as the delegate's arguments. If they do not match, binding is skipped, false is returned, and the log shows which argument is wrong
- `construct` is called every time the screen is shown again, but each binding is made only once
- If a widget is missing from WBP, `bind` returns false and the log shows `bind failed: ... the source or the target is gone`
- Inside a button's handler, do not remove the widget that contains that button from the screen. Only mark it, and remove it on the next tick
- Store received values in props such as GameMode, and have the side that uses them read them in tick. Values remain even if widgets are recreated. When shown again, call `set_value` etc. in `construct` to match widgets to props
- To add a button, add one line each to `widgets`, fns, and `construct` in Rust, and place a Button with the same name in WBP. Until it is placed in WBP, a contract Error appears on every swap

For the binding rules, see [Timers and delegates](#timers-and-delegates)

### Playing WBP animations

Animations are made on the WBP Designer timeline, and Rust only sends a cue by name

```rust
self.play_animation_named("Clear");     // Name given in the WBP. Plays once from the start
```

- Returns true if playback is accepted. Returns false if there is no animation with that name, and `play_animation_named: no animation named ...` appears in LogMolt (use it only for animations that always exist)
- For optional animations (effects that play if present), write `if let Some(anim) = self.animation("Deal") { self.queue_play_animation_forward(anim, 1.0, false); }`. No Error appears if it is missing
- Playback starts on the next frame. There is no end notification, so if you need to continue afterward, call `set_timer` for the animation's length in seconds
- To stop, rewind, or change speed, get the object with `self.animation("Clear")` and pass it to `stop_animation`, `reverse_animation`, `set_playback_speed`, `is_animation_playing`, etc. in `ue.rs`
- You can only get animations created in that screen's WBP. Animations from the parent WBP, and screens created without a WBP (`build_widget`), are not available
- Playing by name was verified in PIE and in a Shipping packaged build

### Writing drag and drop

A UserWidget is grabbed with the mouse and dropped onto another UserWidget. Rust decides whether a drag starts and whether a drop is accepted. Write these in fns with these names and shapes

```rust
fns {
    drag_start() -> bool;                      // Source side. Called when pressed with the left button and moved. true starts the drag
    drag_cancelled(payload: Option<Object>);   // Source side. Ended without being accepted
    drop(payload: Option<Object>) -> bool;     // Target side. Released over this widget. true accepts, false rejects
}
```

![Screen while dragging](figures/designer-03-dragging.png)

While dragging. 1 is the original card, which stays in place (made translucent by Rust's `drag_start`). 2 is the copy that follows the cursor; UE creates it from the same class and copies the values of the original widget's props. 3 is the count Rust calculated

![Screen after dropping onto the drop zone](figures/designer-04-dropped.png)

After dropping onto the drop zone. 1 is the card; Rust's `drop` rewrites its position and restores its opacity. 2 is the empty tray; UE removes the copy. 3 is the state Rust wrote

- The payload is the widget that started the drag. Restore its type with `payload.and_then(|p| p.cast::<Card>())`
- After acceptance, Rust decides where the widget is placed. The sample rewrites the card's Canvas position to the center of the drop zone (`place_in_zone` in `playground.rs`)
- Undo any appearance or props changes you made in `drag_start` yourself. For cancel and reject, `drag_cancelled` is called. On acceptance, `drag_cancelled` is not called, so restore them inside `drop`
- The copy gets the props only after `build_widget` and before `construct`. Put any logic that builds the look from props inside `construct`
- If the name or shape is wrong, the function becomes a plain function and is never called. No error is shown. Do not forget `-> bool`

For how accept, reject, and cancel are decided, see [Drag and drop spec](#drag-and-drop-reference)
## 4. How it works

### Roles of UE and Rust

UE holds the values and the real objects. Rust holds only the rules (the function bodies). A Rust type is a handle (Copy) that points to a UE object. Values that must carry over go in props.

| Item | Owner | After a wasm swap / when Rust stops |
|---|---|---|
| props values | UE objects | Kept |
| Timers, bound delegates | UE | Kept (bound by function name) |
| async (`spawn_task`) in progress | wasm memory | All lost |
| Rust `static` and heap | wasm memory | Starts from scratch |

Destroying actors and widgets is done by UE functions (`destroy_actor`, `remove_from_parent`). Rust has no release procedure on its side.

### Event and data flow

![From UMG input to screen](figures/sequence-ui-event.svg)

The flow when "Click me" in UI Playground is pressed. Rust reads and writes the UE-side props. The text update happens on the next tick (how the sample is built).

- From UE's side, each Rust fn is a real UE function. BP, timers, and delegates call them without knowing the other side is Rust.
- Wasm swaps and one step of async happen at the start of a frame. A swap never happens in the middle of a Rust function.
- Handles are not raw pointers. Calling with the handle of a destroyed object does not crash. It returns false / None / 0. Outside Shipping builds, a Warning then appears in LogMolt ([Calls do nothing](#calls-do-nothing)). If received as `Option<T>`, a destroyed object becomes None.
- To reinterpret a type, check it first: `obj.cast::<T>()` goes to a `uclass!` type, and `obj.cast_ue::<T>()` goes to a UE class. For a class made in Blueprint use `obj.cast_class::<T>("class path")` (T is the type to take it as). `or_null::<T, _>(option)` turns an `Option` of a handle into a handle, the "nothing" handle for None (calls on "nothing" do nothing). To pass "nothing", use `Object::NULL`.

Mapping to UE types (the same for props, fn arguments and return values, and wrappers of UE functions)

| Rust | UE |
|---|---|
| `bool` | bool |
| `i32` | int32, uint8, int8, int16, uint16, integers whose enum is unknown, and bit-flag enums |
| `i64` | int64, uint32, uint64 |
| `f32` / `f64` | float / double |
| `String` | FString, FName, FText and soft references (decided by the other side's type. Rust props are FString). A soft reference (TSoftObjectPtr, TSoftClassPtr) is the path it points to (`/Game/Meshes/SM_Big.SM_Big`). An empty string means it points to nothing |
| `Vec3` / `Rot` / `Color` | FVector / FRotator (degrees) / FLinearColor |
| `Actor` and other handles, `Option<handle>` | UObject pointer, weak reference |
| Structs in `ue.rs` (`HitResult`, `Vector2D`, etc.) | USTRUCT (types that cannot be passed, editor-only types, and removed fields are not included) |
| Enums in `ue.rs` (`ECollisionChannel`, etc.) | UENUM (passed by value) |
| `Vec<T>` | TArray, TSet (TSet order is the order inside UE) |
| `HashMap<K, V>` | TMap (keys are integers, bool, strings, and handles only) |

The type must match the UE-side property type. Mismatched calls and bindings are not performed; the reason is output to LogMolt.

### Defining classes

For a writing example, see [Your first class](#your-first-class).

- One `uclass!` becomes one UE class. The path is `/Script/MoltGame.<type name>`. The UE-side name is PascalCase (`set_speed_from_bp` -> `SetSpeedFromBp`).
- Classes are listed in `sample::with_classes!(...)` in `game/src/lib.rs`. A class that is not listed does not appear in UE (no error is shown). When you remove the sample, replace this line with `molt::module!(...)`. Write only one of them in the wasm.
- Type names must not overlap within the wasm (the same name from another module also overlaps). If you use the sample's names (Card, Wall, etc.), the sample assets make that class their parent.
- Within one class, you cannot write props or fns that become the same name in UE (`set_speed` and `set__speed`, `tick` and `Tick`. UE names are case-insensitive).
- A wasm that hits either of the two cases above is not loaded, and the previous version keeps running. LogMolt shows `shape could not be read: ...` with the overlapping names.
- props are written as `name: type = initial value;`. Read with `self.name().get()`, write with `self.name().set(v)`. They are real UE properties: they can be edited in the Details panel, are visible from BP, and are saved in levels, assets, and saves. In the BP right-click menu, dragging from a pin of that class offers Get and Set under Variables > Molt (other BPs can read and write them too). In a BP whose parent is a Rust class, they also appear in the variable list via My Blueprint's gear > Show Inherited Variables. If you remove a prop that a BP uses, that BP stops with a compile error "property ... could not be found".
- Initial values can also be structs, arrays, and maps. Handle props cannot have one on the props line (None). An initial value that points at a class or an asset goes in `defaults`, below.
- While a handle is stored in a prop, the object it points to is not removed by GC.
- A prop with the same name as a parent class prop is not created, and LogMolt shows `hides a property of the parent class`.
- Class defaults of properties inherited from the parent are changed with `defaults { "Name" = "value"; }`, written after the class line (after `implements`). It is what changing a parent value in the Class Defaults of a Blueprint does. The class's own props can be written by name too (`"icon" = "/Game/UI/T_Icon.T_Icon"`). `defaults { "InitialLifeSpan" = "5.0"; "bCanBeDamaged" = "False"; }`
  - The name is the UE property name (`InitialLifeSpan`, `DefaultPawnClass`; for a variable of a parent Blueprint, the name shown in the Blueprint). The value is UE text: what Copy gives on a value in the Details panel. Classes and assets are written as Copy Reference gives them
  - Placed instances start with that value. Values changed per instance are kept. Values that are read before BeginPlay, such as `DefaultPawnClass` of a GameMode, also go here
  - A line with an unknown name or a value UE cannot read is skipped, with `defaults: ...` in LogMolt. Properties that point at a component, and values inside a component (MaxWalkSpeed of CharacterMovement), cannot be written here: set them in `begin_play`
  - Class and asset values are loaded when Molt builds the class (at startup, and on every swap that changes the shape). Changing `defaults` is a swap that changes the shape
- fns are written as `name(arg: type, ...) -> return type;`. The return value is one value, or a tuple of 2 to 4 (`-> (bool, Vec3)`). Seen from UE, a tuple is a function with output pins in the same order (the same shape as the outputs of a Blueprint function. They are named Out1, Out2 and so on, or after the outputs of the function when the fn implements an interface function or overrides a parent's). Arguments returned by reference and arguments of an `options_enum!` type cannot be written. Arguments total up to 32 slots (`Vec3` and `Rot` take 3, `Color` takes 4, others take 1).

fns written with the names and shapes below are called from UE events. Others become functions that UE can call (BP nodes, timers, delegates). They appear in the BP right-click menu and are added or removed as soon as you save. A fn with the same name as a function of the UE parent class is called from that parent function's entry.

| Parent | fns called from UE |
|---|---|
| Children of Actor or ActorComponent (Pawn, Character, GameModeBase, StaticMeshActor, ...) | `begin_play()`, `tick(dt: f32)`, `end_play()` |
| Children of `Hud` | The three above and `draw_hud()`. Drawing to the canvas (`draw_text` etc.) works only inside `draw_hud`. `canvas_size()` returns the bottom-right corner of the drawing coordinates (width, height), and None outside `draw_hud` |
| `UserWidget` | `build_widget()`, `construct()`, `tick(dt: f32)`, and the three drag and drop functions |
| `GameInstanceSubsystem`, `WorldSubsystem`, `LocalPlayerSubsystem`, `EngineSubsystem` | `initialize()`, `deinitialize()`. GameInstance and World ones also `tick(dt: f32)`, World ones also `world_begin_play()` ([Subsystems and commands](#subsystems-and-commands)) |

- If the name or shape differs from the table, it becomes a plain function and is not called by events (no error is shown).
- `begin_play` and the others are received by overriding the parent's BP events (ReceiveBeginPlay, ...). BP events not in the table can also be received by a fn named in snake case after the UE name (`receive_actor_begin_overlap(other: Option<Actor>)`). Add a `BlueprintImplementableEvent` to your own C++ class and Rust can receive it too.
- Only a class that has `tick` ticks.
- A fn with the same name as a UE parent class function takes the arguments in the same order. The types may be any type Rust can receive them as (a byte as `i32`, Name and Text as `String`, a class as `Option<Object>`). Leave out arguments whose type cannot cross to Rust
- A fn with the same name as a UE parent class function (same when spelled in UE form) but a different shape is not made a UE-callable function, and LogMolt shows `has the same name as the UE function ... Rename it`.

### Inheritance

There are two directions.

![The two directions of inheritance](figures/inheritance.svg)

| Direction | How to write | Behavior |
|---|---|---|
| Inherit a UE parent class | The parent in `name : parent;` is a UE class that a BP can inherit from (a type in `ue.rs`) | The parent's UE functions can be called as they are with `self.` |
| Inherit a Rust class | The parent is a type made with `uclass!` | For events with no same-named function in the child, the parent's function is called. If the child writes the same name, the child's function is called. Only one of them is called |
| Make a WBP or BP with a Rust class as parent | In the editor, choose the Rust class as the parent class | Looks like a WBP, behaves as Rust |
| Make a Rust class with an existing BP as parent | `blueprint_parent!` and `uclass!` | The BP's widgets and variable defaults work as they are. The BP's BeginPlay and other graphs run where Rust calls the parent function |

- Writing a class that a BP cannot inherit from (a function library, ...) as the parent is a Rust compile error. Make function libraries with `ulibrary!` ([Function libraries](#function-libraries)).
- A Rust class inherits the class specifiers of its parent, as a BP child does (Config, which reads values from ini files; NotPlaceable, which keeps it out of levels; ...). With a Config parent, values written in the section of the Rust class itself, `[/Script/MoltGame.Name]`, are read too. Values missing from that section come from the parent. Rust props are not read from ini files.
- When a BP with a Rust class as parent writes its own BeginPlay or other event, the Rust function does not run unless the BP calls the parent with a Parent node, just like a BP child of a BP. UE places the Parent node in a newly created BP. Without it, compiling the BP shows a warning.
- To also run the parent's part, call the parent function from the child function. If you do not, the parent's part does not run. For a Rust parent, write `Brute::begin_play(self.0)`. For a BP parent, use the `blueprint_parent!` type: `EnemyBase::begin_play(self.0)` (`begin_play`, `tick`, `end_play`, `draw_hud`). A Rust parent is written before the child in the class list.
- A function the parent BP made itself is overridden by a fn with the same name and the same shape (the name may differ by spaces, `_` and case: "Take Hit" in the Blueprint is `take_hit`. It is the same as Override Function in a Blueprint: when the parent's graph or UE calls that name, the Rust function runs). Its outputs are written as the return value (a tuple for 2 to 4). With a different shape it is not an override, and LogMolt shows `has the same name as the UE function ... Rename it`.
- To run the parent's part from inside the override, use `parent_fn!(self, "/Game/Enemies/BP_EnemyBase", "TakeHit", (5) -> i32)` (the "Parent: Name" node in a Blueprint). It is written and returns like `bp_fn!`; `bp_fn!` runs the lowest override, and `parent_fn!` runs the function of the class you wrote (or of a class above it when that class has none). For a BlueprintNativeEvent of a C++ class the C++ body runs (`parent_fn!(self, "/Script/Engine.Character", "OnJumped", ())`). Writing the class itself there calls its own override again and never ends.
- As between BPs, the order of BeginPlay and other events is set by where the parent is called, because Rust's `begin_play` runs as an override of the BP event. Put the Parent node (BP) or the parent function call (Rust) first, and they run from parent to child. For example, with C++ > BP1 > Rust1 > BP2 > Rust2 where each calls its parent first: BP1's graph → Rust1 → BP2's nodes after its Parent node → Rust2.
- A WBP whose parent is a Rust class loses its parent if you change that class's name or remove it from the list. Do not save in that state.
- For BP instances whose parent is a Rust class: a change in shape (adding or removing props or fns) resets the values set on the BP's variables during play back to their defaults. Rust props remain. Put values that must persist across swaps in props.
- A Rust class with a WBP as its parent cannot be made (the WBP's widgets would not appear). LogMolt shows `parent ... cannot be used: reason`, and only that class is not made. Use the reverse form, "WBP with a Rust class as parent."

Making an existing BP the parent

```rust
blueprint_parent!(pub EnemyBase: Actor = "/Game/Enemies/BP_EnemyBase");

uclass! {
    pub Brute : EnemyBase;
    props { }
    fns { begin_play(); }
}

impl Brute {
    fn begin_play(self) {
        EnemyBase::begin_play(self.0); // the parent BP's BeginPlay graph. It does not run unless you write this
    }
}
```

- Any BP that a BP can inherit from can be the parent (not a WBP. A WBP with a Rust class as parent is a different form, as described in [Building UI](#3-building-ui)).
- The second argument (`Actor`) is the UE type that the BP inherits. The path is the BP asset's path ([Writing paths](#writing-paths)).
- What you create is a new child class of the BP (`Brute`). The BP itself does not change. Place or spawn `Brute` where Rust processing is needed. Only `Brute` is written in the class list.
- Read and write BP variables with `ue_prop!(self, "<BP class path>", "variable name", type)`.
- When the parent BP is recompiled, the Rust class is recreated and the placed objects are placed again.
- If the path has no BP, the Rust class is not created, and LogMolt shows `parent ... cannot be used: reason`.
- Call functions and custom events that the BP itself has made with `bp_fn!`. Write the name as the BP shows it (spaces included; a variable is fine too). Pass the arguments as values in the order of the BP's inputs, and write the return type after `->`. The return value is the BP's output (a tuple in output order if there are several).

```rust
let score = bp_fn!(self, "/Game/Enemies/BP_EnemyBase", "AddScore", (5, "boss".to_string()) -> i32); // Option<i32>
bp_fn!(self, "/Game/Enemies/BP_EnemyBase", "Flash", ());                                            // bool: whether it was called
```

  - If the object is gone, the function does not exist, or the number of arguments does not match, it is not called and you get `None` or `false`. LogMolt shows the reason.
  - Only the number of arguments and return values is checked. If the types differ but the counts match, the call goes through and the values are garbled. Match the BP function's types.
  - Pass strings as `String`.
  - A function whose return value or output cannot cross to Rust can be called too. That value is dropped (do not write it after `->`). This reaches C++ functions that are not in `ue.rs` (PlayAnimation of `UserWidget`) by class path and name.

### Calling UE functions

You can call UE functions exposed to BP as Rust functions (`Molt/molt/src/ue.rs`. Do not edit by hand).

```rust
let (found, hit) = KismetSystemLibrary::line_trace_single(*self, start, end, ETraceTypeQuery::TraceTypeQuery1, false, &ignore, EDrawDebugTrace::None, false, Color::WHITE, Color::WHITE, 0.0);
ue_prop!(player, "/Script/Engine.PlayerController", "bShowMouseCursor", bool).set(true);
```

- Names are snake_case. A leading `K2_` is dropped. Strings are `&str`, arrays are `&[T]`, structs are `&T`, and enums are passed as the enums in `ue.rs` (`i32` when the enum is unknown).
- Arguments returned by reference are included in the return value (the return value, then the reference-returned arguments, in order). A function with no return value returns a bool for whether it could be called.
- For settings that can only be reached through a property, with no function, use `ue_prop!`. The class path can differ per call, such as a path received as an argument.
- `ue_prop!` reads and writes any C++ UPROPERTY, even one not exposed to BP (including Config-only ones). For DeveloperSettings values, get the class default object with `load` and pass it (`load::<Object>("/Script/<Module>.Default__<Class>")`). Writing changes only the value in memory; it is not saved to the ini.
- A C++ function that BP can override (BlueprintNativeEvent) runs the BP or Rust override of the object it is called on (the same as when UE calls it from C++).
- Functions that take interfaces or delegates as arguments are not generated. The reason is in `Molt/molt/ue_skipped.txt`.
- Soft reference (TSoftObjectPtr, TSoftClassPtr) arguments, return values and variables cross as the path they point to. Load with `load` (at once) or `load_async(path).await` (in the background).
- `Default::default()` of a struct in `ue.rs` is the value UE gives a freshly made struct (`Transform` has scale 1, `time` of `HitResult` is 1). `Vec3`, `Rot` and `Color` are 0.
- Functions that take a random stream (`RandomStream`) also return the advanced stream (`let (value, stream) = KismetMathLibrary::random_float_from_stream(&stream);`). Pass the returned one to the next call. Otherwise the same number keeps coming out.
- Whether a function can be called depends on whether it is visible to UE reflection, not on whether it uses templates. UFUNCTIONs and functions made in BP are visible, and TArray, TSet, and TMap arguments are passed as the types in the type mapping table in [Event and data flow](#event-and-data-flow). BP functions called with `bp_fn!` follow the same rule.
- C++ functions that are not UFUNCTIONs cannot be called. Mark them UFUNCTION(BlueprintCallable), or wrap them in a [dedicated entry](#calling-c-functions-directly). Dedicated entries cannot carry arrays or maps.
- Functions whose TMap key is a struct (`FVector`, `FGameplayTag`, and so on) are not generated. BP functions that use a struct as a Map key cannot be called with `bp_fn!` either.
- Callable classes are those in the Binding Classes project setting. The default `*` covers all classes from the engine, enabled plugins, and game modules that also exist in the packaged build (editor-only classes are excluded).
- Structs and enums used by UE functions, plus this project's ones that BP can use as variables (BlueprintType), are written and can be the types of props and fns. This project's ones (game modules, plugins in the project's Plugins folder, and structs and enums made in the editor) go to `ue_project`; engine ones go to `ue.rs` in `molt`. For engine ones that no function uses, list them in Binding Classes (`/Script/Engine.AlphaBlend`). Enum props and fns show that enum's dropdown in BP.
- In your game's Rust, `use ue_project::*;` brings in both this project's types and everything in `molt`.
- A draft from `molt.BpToRust` also starts with `use ue_project::*;` when the workspace has `ue_project` (for Blueprints that use structs and enums made in the editor). Otherwise it starts with `use molt::*;`.
- Enum entries in `ue.rs` keep their UE names (`ECollisionChannel::ECC_Pawn`). Symbols a Rust name cannot have become `_`, non-ASCII characters become their code points (`u30B9_u30C6`), and names that clash with keywords get a trailing `_`. Entries whose fixed names clash all get their value appended (`Wide_Shot_5`, `Wide_Shot_6`). Names do not depend on the entry order, so adding an entry in C++ does not change existing names (adding a clashing entry changes them, and the Rust compile stops). Use `value()` for the UE value, `from_value()` to go back, and `i32::from(value)` where an `i32` is needed. A value `ue.rs` does not know (an entry just added in C++) reads as the first entry.
- Structs and enums made in the editor (User Defined Struct, User Defined Enum) are written with the names given in the editor. Field names are snake_case. Fields whose names collide after fixing all get a mark made from their internal names (`hit_points_7eb9`).
- When this project's types change, the editor rewrites `ue_project` and builds. It looks at startup, after Live Coding, and when a struct or enum asset is saved. The names of the changed types appear at the bottom right and in the log (LogMolt). If Rust uses a field that is gone, that build stops (the old behavior stays). Only `ue_project` and what depends on it are rebuilt, in under a second.
- After you add a plugin, upgrade the engine, upgrade Molt, or change Binding Classes, run `molt.GenBindings` in the console. No C++ build is needed. Only right after `ue.rs` changes does cargo take 1 to 2 minutes, once.
- `molt.GenBindings` writes the classes of the modules that are loaded when you run it. If more modules are loaded because of windows you opened or features you turned on, `ue.rs` can gain a few classes on each run (platform settings, engine test classes, and so on). The extra classes do no harm, but they show up as a diff in version control. If no type you need was added, you can revert `ue.rs` and `ue_skipped.txt`.
- In a workspace made by a version without `ue_project`, add `ue_project = { path = "../ue_project" }` to `[dependencies]` in `game/Cargo.toml`.
- Structs and enums made in the editor that only Rust uses are not packaged unless some asset refers to them (not verified). Put their folder in Directories to Always Cook.
- To narrow the list, remove `*` and list entries in the form `/Script/Engine.KismetMathLibrary`. Structs and enums can be listed the same way (`/Script/Engine.HitResult`).

Entry points for creating and finding

| Entry point | What it does |
|---|---|
| `spawn::<T>(ctx, position)` / `spawn_class::<T>(ctx, class, position)` | Places a `uclass!` class / a UE class. The class is a path string (`"/Game/BP_Enemy"`) or a variable that holds a class (an `Option<Object>` prop, the result of `class_of`). An empty variable gives None |
| `spawn_with::<T>(ctx, position, \|it\| { ... })` / `spawn_class_with::<T>(ctx, class, position, \|it\| { ... })` | Sets values before the actor is placed (Expose on Spawn in a Blueprint). `{ ... }` runs once after the actor exists and before its construction script and BeginPlay. When it cannot be placed, the closure is not called and the result is None. A value set after `spawn` is too late for `begin_play` |
| `actor.add_component::<T>("name")` | Adds a component. Types that cannot be placed as they are (UE abstract classes such as `PrimitiveComponent`) are not added, and None is returned |
| `actor.add_component_with::<T>("class path", "name", parent, &[("Property", "value")])` | Adds one with settings. Values use UE's text form (what Copy gives in the Details panel) and go in before the component appears in the world. With `Object::NULL` as the parent it attaches to the root, or becomes the root when there is none. An unknown name or an unreadable value skips only that one, with a log line |
| `actor.add_component_at::<T>(..., &transform)` | The same, plus the place relative to the parent. The place also goes in before it appears, so a component whose Mobility is Static can be placed |
| `create_widget::<T>(ctx)` / `create_widget_of::<T>(ctx, class)` | Creates a UserWidget. The class is passed the same way as for `spawn_class` |
| `new_object::<T>(owner)` / `new_object_of::<T>(owner, class)` | Creates an instance of a class based on Object. The class is passed the same way as for `spawn_class`. It is destroyed together with its owner. Actor classes are not created and give None (`new_object failed ...`). Place Actors with `spawn` or `spawn_class` |
| `load::<T>("path")` / `exists("path")` | Loads (None and one Error line if missing) / checks existence only, without loading |
| `class_of::<T>()` | The `uclass!` class itself. Pass it to functions that take TSubclassOf |
| `class_default(class)` | The class default object (what Get Class Defaults reads in a Blueprint). The class is the value of `load`, `class_of`, or a variable that holds a class. Read its variables with `ue_prop!`. It is meant for reading: writing here changes the initial value of everything made afterwards |
| `table_row::<RowStruct>(table, "RowName")` | Reads one row of a data table (Get Data Table Row in a Blueprint). It returns an `Option`: `None` when the row does not exist, when the object is not a data table, or when the type is neither the row struct of the table nor a parent of it (a type mismatch also logs a Warning to LogMolt). The row struct is a type from `ue.rs` or `ue_project`. Every read copies the whole row, so keep the value when the same row is read every frame |

`ctx` decides which world is used. Your own (`*self`) is fine. If it cannot be created, None is returned and the reason appears in LogMolt.

#### Writing paths

Assets and Blueprint classes are written by the location and name they have in the Content Browser.

| Target | How to write |
|---|---|
| Asset (mesh, material, etc.) | `/Game/Folder/Name`. Engine assets are `/Engine/...`, plugin assets are `/PluginName/...` |
| Blueprint or Widget Blueprint class | Same form (`/Game/UI/WBP_ScoreBoard`) |
| C++ class | `/Script/ModuleName.ClassName` (`/Script/Engine.PlayerController`) |

- The UE notation (`/Game/Folder/Name.Name`; a Blueprint class is `/Game/Folder/Name.Name_C`) also resolves to the same object. A path copied with "Copy Reference" in the editor can be pasted as it is.
- If you give a Blueprint path to `load`, it loads the asset, not the class. Where a class is needed (`spawn_class`, `create_widget_of`, `blueprint_parent!`, `ue_prop!`), the same path is used to look up the class.

### Calling C++ functions directly

Call C++ functions not exposed to BP, and functions that run many times per tick, directly through the dedicated entry point. Write the same name and type on the C++ and Rust sides, one line each. In the editor, functions in `ue.rs` go through reflection, so the dedicated entry point is lighter. In packaged builds, a dedicated entry point is built as a plain call to the C++ function (only entry points that carry a `String` take the same path as in the editor).

```cpp
// .cpp of the game module. Add MoltCore to the Build.cs dependencies
#include "MLT_Host.h"
MLT_HOST(my_speed, [](const AActor* Actor) -> double { return Actor->GetVelocity().Size(); });
```

```rust
molt::host! { fn my_speed(actor: Actor) -> f64; }

let speed = my_speed(*self).unwrap_or(0.0);
```

- Types are bool, i32, i64, f32, f64, `Vec3` (FVector), `Rot` (FRotator), `String` (FString), and handle types (pointers to UObject subclasses).
- The return value is `Option`. If an argument object was destroyed or the type is wrong, None is returned without calling C++. An entry with no return value returns a bool for whether it could be called.
- A wasm whose name and types do not match the C++ is not loaded, and the previous version keeps running. LogMolt shows both types.
- When you add or change a C++ entry, close the editor and build the C++. The Rust side is swapped on save as before.
- C++ lambdas may capture nothing. Names beginning with `molt_` are used by the plugin.
- Frequently used ones are already provided by the plugin: Actor's `location`, `set_location`, `rotation`, `set_rotation`, `set_location_rotation`, `add_offset`, `forward`, `right`, `up`, and `velocity`, and SceneComponent's `location` and `set_location`.

### Timers and delegates

```rust
self.set_timer("spawn_chaser", 2.5, true);                    // function name, seconds, whether to repeat
self.clear_timer("spawn_chaser");
shape.bind("OnComponentBeginOverlap", *self, "on_touch");     // delegate name, receiver, function name
```

- Both bind by function name, so they remain when the wasm is swapped. The return value is whether the binding succeeded.
- A timer calls a function in its own fns that takes no arguments and returns nothing. If there is none, the timer is not set, false is returned, and LogMolt shows `set_timer failed ...`. Setting a timer on the same function again replaces the previous one.
- When the UE timer handle is needed, use `let handle = self.set_timer_handle("spawn_chaser", 2.5, true);` (the return value of Set Timer by Event in a Blueprint). It is the real handle, so it goes straight into the `KismetSystemLibrary` functions that take one: `is_timer_active_handle(self, &handle)`, `pause_timer_handle`, `un_pause_timer_handle`, `get_timer_remaining_time_handle`, and `clear_and_invalidate_timer_handle(self, &handle)` (stops it and returns the invalidated handle). `self.timer_handle("spawn_chaser")` also gives the handle of a timer that is set, and an invalid one (`handle` is 0) when none is.
- The seconds must be above 0. With 0, a negative number or NaN the timer is not set, false is returned, and LogMolt shows `set_timer failed: ... The seconds must be above 0` (UE reads 0 or less as "clear the timer"). Stop a timer with `clear_timer`.
- A delegate calls a function in fns whose arguments match the delegate's in order. Write the types from the table in [Mapping to UE types](#event-and-data-flow) (an enum is the enum in `ue.rs` or `i32`, uint8 is `i32`, FName and FText are `String`). If they do not match, it is not bound, and LogMolt shows `bind failed: delegate -> function: reason`.
- Binding the same pair twice still calls the function only once.
- An RPC fn (`server` and so on) can only be bound to a delegate whose arguments also have the same memory layout. When there is an enum class, a uint8 or enum received as `i32`, an FName or an FText, receive it in an ordinary fn and call the RPC from there.
- To unbind, use `unbind` (Unbind Event in a Blueprint) with the same three values as `bind`, or `unbind_all("Delegate")` (Unbind All Events), which also removes what a Blueprint bound. Unbinding a pair that is not bound does nothing and returns true. It returns false, with `unbind failed ...` in LogMolt, when the source or the receiver is gone or the delegate name does not exist. A pair that was unbound does not come back when the wasm is swapped.

### Event dispatchers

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
            self.died(100); // calls everything bound (Broadcast)
        }
    }
}
```

- Each line in `events` becomes the same thing as a BP Event Dispatcher (Died). In the BP right-click menu, dragging from a pin of that class offers Bind Event to Died, Assign Died, Call Died, and Unbind. For an actor placed in a level, it also appears under Add Event for <placed actor name> in the Level Blueprint.
- To fire it from Rust, call the function with the same name as the event. It returns true even when nothing is bound, and false if self is gone.
- To receive it in Rust, use `bind` (`other.bind("Died", *self, "on_enemy_died")`). The rules are the same as Timers and delegates above.
- To fire an event dispatcher of a Blueprint class from Rust, use `call_event!(object, "class path", "Name", (arguments, ...))` (Call in a Blueprint): `molt::call_event!(door, "/Game/BP_Door.BP_Door_C", "OnOpened", (3, true))`. Write the arguments in the order of the dispatcher's inputs. It reaches dispatchers of Blueprints and `events` of `uclass!`. A delegate declared in C++ (OnActorBeginOverlap and the like) cannot be found this way and gives false.
- Argument types are the same as fns. There is no return value.
- When a swap changes the shape, bindings made in BP and in Rust remain. Bindings for an event removed from events are dropped.
- Write it after `fns` and before `commands`.

### Interfaces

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

// The calling side. Whatever class the target is, the call arrives if it implements the interface
if target.implements("/Game/BPI_Usable") {
    let ok = bp_fn!(target, "/Game/BPI_Usable", "CanUse", (Some(me)) -> bool).unwrap_or(false);
    bp_fn!(target, "/Game/BPI_Usable", "Interact", (Some(me)));
}
```

- Writing `implements { "path"; }` after the class line makes the class implement that interface. The path is a Blueprint interface (`/Game/BPI_Usable`) or a C++ one (`/Script/Module.Name`), and several can be listed. Does Implement Interface in a Blueprint becomes true, and calls from Message nodes and from interface-typed pins arrive.
- A fn with the name of an interface function is its implementation (Interact is `interact`, CanUse is `can_use`). Write the arguments in the same order as the inputs, and the output as the return value. The types may be any type Rust can receive them as (a Blueprint byte as `i32`, Name and Text as `String`, a class as `Option<Object>`). Leave out inputs whose type cannot cross to Rust (for 2 to 4 outputs, a tuple in the same order: `-> (i32, bool)`).
- A function that is not written does nothing when called, and its outputs are zero values (the same as leaving it unimplemented in a Blueprint).
- A function with five or more outputs, or with a by-reference input, cannot be implemented by a fn. The same goes for a fn whose argument types or count differ. LogMolt shows `cannot implement ...` or `different parameters`, and the function is treated as not written.
- The fn name is turned into the UE spelling to compare (`can_use` → CanUse). When no function has that spelling, a Blueprint function whose name differs only by spaces, `_` and case is implemented (a function named "Can Use" in the Blueprint is `can_use` too). A function whose name has other symbols cannot be implemented.
- To call from Rust, give `bp_fn!` the path of the interface. When the target does not implement it, nothing happens and the result is `None` or `false`. Two or more outputs come back as a tuple (`-> (i32, bool)`).
- `obj.implements("path")` tells whether an object implements it (Does Implement Interface in a Blueprint).
- When the path is not found or is not an interface, LogMolt shows `implements ... cannot be used` and only that interface is left out. The path is a string, so a Blueprint interface that nothing else references is not packaged (add it to Additional Asset Directories to Cook).
- C++ code that calls virtual functions through `Cast<IFoo>(obj)` is not reached (the same as an implementation in a Blueprint). Code that calls `IFoo::Execute_Function(obj)` is.
- Adding or removing `implements` is a swap that changes the shape of the class.

### Subsystems and commands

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

- With `GameInstanceSubsystem`, `WorldSubsystem`, `LocalPlayerSubsystem` or `EngineSubsystem` as the parent, the class becomes a UE subsystem.
- When they are made: GameInstance and LocalPlayer ones when play starts (PIE or game). World ones for each game and PIE world, never for the editor world. Engine ones after startup, once the wasm is loaded.
- Get the instance with `molt::subsystem::<ArenaCheats>(self)`. It returns the one in self's world, or None.
- When the wasm is swapped, a class whose shape is unchanged is not remade (its props stay). For a class whose shape changed, the old instance is removed and a new one added. The old one gets no `deinitialize`, and the new one starts from `initialize`. In a world already playing, `world_begin_play` is called too.
- Instances of a class removed from the wasm stay until their owner ends (PIE ends, the editor closes), and do nothing.
- Only a class that has `tick` ticks, and it stops while the game is paused.

Commands

- `commands` lists console names and the fns they call. Only subsystem classes can have them (on other classes they are not registered, and LogMolt shows an Error).
- The function must be `fn(self, args: Vec<String>)`. The words typed after the name go into args, split at spaces. A function of another shape is a Rust compile error.
- Typing the command calls the instance in that world. Typed in the editor's Output Log box, it reaches the PIE instance while PIE runs. If there is no instance, LogMolt shows `there is no ... here` and nothing happens.
- Commands are registered again when a save swaps the wasm. A renamed command loses its old name.
- A name used by another class keeps the wasm out (`two commands are named ...`). A name C++ or BP registered first is not overwritten, and LogMolt shows an Error.
- Commands are not registered in Shipping.
- Prefix the names with your own project's (the sample uses `sample.`).

### Function libraries

Write functions without state with `ulibrary!`. In BP they show up as functions with no target (the same as UE function libraries).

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

- The functions take no `self`. You cannot write props. Keep lasting values in a subsystem or an actor.
- An argument named `world_context` (of type `Object` or `Option<Object>`) becomes UE's WorldContext. In BP the pin is hidden and the calling BP is passed. Pass it to functions that need a world, such as spawn.
- From Rust, call them as plain functions: `Combat::damage(10, 3)`.
- Also list the library in the class list (`module!`).
- They cannot be called from outside the game thread (such as functions that run on the AnimBP thread). Such a call does not enter Rust and returns zero values.

### Replication and RPC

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

- `replicated` on the class line makes an Actor or ActorComponent replicate by default (Replicates). An Actor also uses the registered list for the Objects added to it (bReplicateUsingRegisteredSubObjectList).
- `=> replicated` on a prop sends it from the server. The condition in `replicated(condition)` is one of `none`, `initial_only`, `owner_only`, `skip_owner`, `simulated_only`, `autonomous_only`, `simulated_or_physics`, `initial_or_owner`, `replay_or_owner`, `replay_only`, `skip_replay`, `never`.
- `notify = function` is called on the receiving side when an arriving value differs. Write it in fns as `on_hp()`, or `on_hp(old: i32)` to receive the previous value. It is not called on the server for a value the server set itself.
- `server`, `client` or `multicast` at the head of a fn makes it an RPC. By default it is resent until it arrives (Reliable). Add `unreliable` to send it once. An RPC cannot return a value.
- Send from Rust with `molt::rpc!(self.fire(dir))`, or `molt::rpc!(Ship::fire(ship, dir))` for an object of another type or outside its impl. Calling `self.fire(dir)` directly runs the body right there and sends nothing. A call from BP is sent.
- `=> validate(function)` runs on the receiving server before the body. If it returns false, the body is not called and the sending client is disconnected.
- A client can send a server RPC only on objects it owns (its Pawn, its PlayerController, or what was given to it with set_owner). This is UE's rule.
- A class whose parent is `Object` and that has `replicated` travels with its owning Actor or ActorComponent. On the server, make it with `new_object::<T>(owner)` and add it with `molt::add_replicated_sub_object(owner, obj)`. Its RPCs go through the owner's connection.
- In a project that uses the Push Model, a prop's `set` still tells UE the value changed.
- When PIE runs several players in one editor, each player from the second on gets its own Rust statics (as in a packaged game, the server and clients do not share them). Only the first player stops at breakpoints.
- While a networked PIE is running, a save that changes a class's shape waits until PIE ends (shown at the bottom right). A change inside function bodies applies at once.

### Props chosen from a list

Makes a string prop chosen from a list in the Details panel (UE's GetOptions).

```rust
molt::options_enum! { pub enum Mode { Easy, Normal, Hard } }

uclass! {
    pub Stage : Actor;
    props {
        mode: Mode = Mode::Normal => options(mode_names);   // held as a Rust enum
        map: String = "Forest".to_string() => options(map_names);   // held as a string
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

- `=> options(function)` can be put on String props and on `options_enum!` types. Write the function in fns as `name() -> Vec<String>;`.
- The Details panel calls the function each time it opens to build the list. Changing what the list contains is not a shape change.
- The value is saved as the name string. BP also sees a string (it can branch with Switch on String).
- For an `options_enum!` type, `self.mode().get()` returns the enum in Rust. A name not in the list (such as a removed item) reads as the first item.
- If the function is missing or has the wrong shape, no list appears, and LogMolt shows `options of prop ...`.

### DataAsset

With `PrimaryDataAsset` as the parent, the props become the fields of a Data Asset. Pick the class when you create a Data Asset in the Content Browser.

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

- Read it with `molt::load::<ItemData>("/Game/Items/DA_Sword")`, then `item.power().get()`.
- The parent is `PrimaryDataAsset`. `DataAsset` cannot be a parent because a BP cannot inherit from it.
- Do not point to a Data Asset of a Rust class with a hard reference from the defaults of your own C++ class. Use a soft reference (`TSoftObjectPtr`). In a packaged build, Rust classes are created partway through engine startup, too late for anything loaded in the initial load. References from BPs, maps, `load` during play, and the Asset Manager are in time.

### Drag and drop reference

![Drag and drop states](figures/state-dragdrop.svg)

The "sample" in the figure refers to the behavior in UI Playground.

| What happened | Function called | UE side |
|---|---|---|
| Pressed the left button and moved slightly | `drag_start` on the carrying side | If true, the operation and a copy of the cursor are created. If false, nothing starts |
| Released over a widget with `drop`, and it returned true (accepted) | `drop` on the receiving side | Ends. `drag_cancelled` is not called |
| `drop` returned false (rejected) | `drop` on the receiving side, then `drag_cancelled` on the carrying side | Ends |
| Released outside the frame, pressed Esc, or released over a place with no `drop` (cancelled) | `drag_cancelled` on the carrying side | Ends |

- Both the carrying side and the receiving side must be Rust UserWidgets.
- Only the left button starts a drag. The press position is not passed to Rust.
- The receiving side is decided by the frontmost widget under the drop point. A widget without `drop` passes the drop to its parent widget. If none accepts it, the drag is cancelled.
- Not available: an event that reports when a drag enters or leaves the receiving side, a way to change the cursor's appearance, and a way to choose the reference point for position.

### Input

- `key_down(ctx, "W")` checks whether a key is held down right now. Call it every frame inside tick. Names are UE key names (`"SpaceBar"`, `"Left"`, `"Escape"`, etc.)
- `key_pressed(ctx, "F")` is true only once, at the moment the key goes down. Call it every frame inside tick. Mouse buttons work the same way (`"LeftMouseButton"`).
- `key_pressed` remembers each pair of asker (ctx) and key. Two objects asking about the same key do not take the press from each other. If the same object asks twice in one frame, the second answer is false.
- The first time `key_pressed` is asked, it answers false even if the key is down. The same holds right after a hot reload, so a key that is being held is not read as a new press.
- There is no event-style callback for a key press.
- There are no events for keys, mouse movement, or hover on a UserWidget, and no way to bind them to input actions.
- To receive keys in a UserWidget, either receive them in the WBP graph and call the Rust fns from nodes, or check `key_down` in tick.
- Esc during a drag is separate: UE cancels the drag, and `drag_cancelled` is called.

### Saving

Props of a Rust class whose parent is `SaveGame` are kept as they are in the save file.

```rust
// Write (ArenaSave is a uclass! with SaveGame as its parent)
if let Some(save) = class_of::<ArenaSave>().and_then(GameplayStatics::create_save_game_object).and_then(|s| s.cast::<ArenaSave>()) {
    save.best().set(12);
    GameplayStatics::save_game_to_slot(save, "ShapeRush", 0);
}
// Read
let best = GameplayStatics::load_game_from_slot("ShapeRush", 0).and_then(|s| s.cast::<ArenaSave>()).map(|s| s.best().get());
```

For where the save goes, see [Editor vs packaged builds](#editor-vs-packaged-builds).

### async, logging and profiling

```rust
spawn_task(*self, async move {
    delay(1.0).await;
    self.restart();
});
```

- `spawn_task(owner, async ...)`, `delay(seconds).await`, `delay_real(seconds).await`, `next_frame().await`. There is no way to cancel. A task whose owner is gone is discarded.
- Hot swap and rebuilding the Rust after it stops drop all tasks. The number dropped is shown as a Warning. `begin_play` is not called again afterward, so for tasks that must not be lost, start them again on each trigger (event or timer).
- `delay` waits in game time. Like `set_timer`, it stops while the game is paused and follows Global Time Dilation. After moving to another level, it waits only for the seconds that were left.
- `delay_real` waits in real time. It keeps going while the game is paused, so use it for effects on a pause screen.
- `next_frame` keeps going while the game is paused.
- When the owner is not in a game world (an EngineSubsystem, or a level being edited), `delay` also waits in real time.

The counterparts of a Blueprint Timeline and of the nodes with a clock mark (latent nodes):

```rust
spawn_task(*self, async move {
    // t goes from 0.0 to 1.0 over 0.5 seconds. The code after it runs when it ends
    timeline(0.5, |t| door.set_rotation(Rot::new(0.0, 90.0 * t, 0.0))).await;
    // Call a latent UE function and wait until it ends. Pass info as the latent_info argument
    latent(|info| KismetSystemLibrary::delay(*self, 0.3, info)).await;
});
```

- `timeline(seconds, |t| ...)` passes `t` (0.0 to 1.0) every frame. The first call comes at once with 0.0, the last one is exactly 1.0, and the code after it continues in that frame. With 0 seconds or less, or NaN, it is called once with 1.0.
- The clock is the same as `delay` (it stops while paused and follows Global Time Dilation). `timeline_real` runs in real time.
- To use a curve, pass `t` through it. Either write the keys and get the value with `curve_value(&keys, time)`, or load a curve asset and use `get_float_value` of `CurveFloat`. `curve_value` uses the same formula as UE curves; a key goes to the next one by `CurveInterp::Linear`, `Constant` or `Cubic` (with tangents). Weighted tangents are not handled.
- Play and Reverse of a Blueprint Timeline (turning back half way) are written by keeping the current ratio in props. Advance a number each time a new move starts, and do nothing inside an older `timeline` when the number differs.
- `play_timeline(forward, length, looping, || position, |old, new, events, update| ...)` moves a position (seconds) the way a Blueprint Timeline does. It moves the position every frame and calls the last function each time it moves: `events` is true where events fire, `update` is true where Update fires, and returning false stops it. It ends with true when a Timeline that does not loop reaches its end. A looping one goes to the end on the frame it passes it, jumps to the other end, and moves on by what was left over. `timeline_crossed(old, new, forward, length, key time)` tells whether that move passed an event key (the boundaries are the same as in UE). `molt.BpToRust` uses them to write Timeline nodes.
- `load_async::<T>(path).await` loads an asset or a class in the background (Async Load Asset in Blueprint). It waits until the load ends and returns what was loaded as `Option<T>`. A missing path or an empty string gives None, with no Error in the log. Even for something already in memory, it ends on the next frame at the earliest.

```rust
const TRACK: [CurveKey; 2] = [CurveKey::new(0.0, 0.0, CurveInterp::Cubic, 0.0, 7.3), CurveKey::new(0.3, 1.0, CurveInterp::Linear, 0.0, 0.0)];

// to is 1.0 (Play) or 0.0 (Reverse). alpha and run are props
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

- `timeline` starts moving about 2 frames later than a Blueprint Timeline (a `spawn_task` body advances from the next frame, and the first call passes 0.0). The curve it follows and the place it stops are the same.
- `latent(|info| ...)` is for the functions in `ue.rs` that take a `latent_info` argument (`delay`, `move_component_to`, `load_stream_level` and so on). The function is called right where `latent(...)` is written, and `await` waits for its end. Any number of them can wait at the same time.
- The value of `await` is a bool: true when it ran to the end. When the function started nothing (for example it was given an object with no world), the wait ends at once with false.
- The wait continues across a level change (UE keeps latent actions in the GameInstance). The code after it runs if the owner of the `spawn_task` is still there.
- It does not end while the game is paused (UE does not advance latent actions). It ends after the game resumes.
- Each `latent` is its own wait. Calling `retriggerable_delay` again does not extend the earlier wait, so for a wait that must be extended, set a timer again with `set_timer`.
- Both keep their state in wasm memory and are lost on a hot swap (like `delay`). If the rest is needed, keep the target value in props and start it again.

| Macro | What it does |
|---|---|
| `log!` / `warn!` / `error!` | Writes one line to LogMolt. The location (file:line) is added. |
| `watch!(obj, "name", value)` | Keeps showing it on a fixed line on screen. After you stop calling it, it stays gray for 5 seconds, then disappears. It does not disappear while play is paused. |
| `watch!(expr)` | Same. The name becomes the text of the expression and the location (file:line). |
| `changed!(obj, "name", value)` | Writes to the log only when the value changes. |
| `trace!(expr)` | Writes "expr = value" to the log and returns the value as is. |

Profiling: in the console, `molt.Profile 1` (turn off with `0`). For each function it shows the time spent in Rust and the time spent in UE functions called from Rust. In packaged builds, calls that are built as plain calls (dedicated entry points, `location()`, reading and writing props, and so on) are counted on the Rust side. `molt.Profile dump` writes the table to the log and to CSV in `Saved/Profiling/Molt`. With the launch argument `-MltProfile`, the table is written at exit (same in packaged builds. The Shipping CSV goes to `%LOCALAPPDATA%\<project name>\Saved\Profiling\Molt`). To time part of a function, use `molt::scope!("name");` (do not put it in an inner loop that runs tens of thousands of times).

### Moving many objects

Calculation inside Rust is not far from C++. The cost is the crossing between UE and Rust: each object with a tick adds one crossing per frame. When many objects move the same way (flocks, bullets, enemy AI), do not give each one a tick. Run them all from the tick of one manager (a GameMode, a WorldSubsystem, or a manager actor)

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

- `molt::locations(&objects)` reads every location in one call. Objects that are gone read as `Vec3::ZERO`
- `molt::set_locations(&objects, &locations)` writes them in one call. It moves as many as the shorter list and skips objects that are gone. It returns how many it moved. It moves them the same way as `set_location` (no sweep)
- Calling `location()` and `set_location()` one by one is already much faster once the ticks are gathered in one place. The batch calls are the extra step on top
- The moved objects do not write a tick (a class without `tick` in fns is not put on UE's Tick)
- The sample is `ArenaMode::move_chasers` in Shape Rush
- Work that runs a heavy calculation tens of thousands of times per frame, such as path finding or nearest-neighbor search, belongs in C++ using UE's threads (`ParallelFor` and others). Expose it as a [dedicated entry point](#calling-c-functions-directly) or a UFUNCTION and call it once per frame with the whole list. Rust only runs on the game thread
- Do not turn on SIMD instructions (`target-feature=+simd128`). The packaged build's conversion (wasm2c) cannot build SIMD wasm

### Writing tests

A test is a piece of code that records "when I do this, that should happen". Running `cargo test` in the `Molt` folder checks all of them again without starting UE. What it checks is the rules written in Rust (calculation, judgment, how values change). The fake host `molt::mock` stands in for UE

For the `Spinner` in [Your first class](#your-first-class), write this at the bottom of the same file

```rust
#[cfg(test)]
mod tests {
    use super::*;
    use molt::{mock, Handle, Value};

    const SET_ROTATION: &str = "/Script/Engine.Actor::K2_SetActorRotation";

    // One tick turns it by speed × dt
    #[test]
    fn tick_turns_by_speed_times_dt() {
        // Arrange: empty the fake world and put one Spinner in it
        mock::reset();
        let spinner = Spinner::from_raw(mock::spawn_of("Spinner"));
        spinner.speed().set(90.0);
        // Act
        spinner.tick(0.5);
        // Assert: the rotation handed to UE is 45 degrees
        let call = mock::calls().into_iter().find(|call| call.0 == SET_ROTATION).unwrap();
        assert_eq!(Rot::read(&call.2), Rot::new(0.0, 45.0, 0.0));
    }
}
```

- The shape is "arrange, act, assert". When an `assert!` or `assert_eq!` fails, the name of the test and the failing line are printed
- Write the promise the test keeps as a one-line comment above it. Write tests for promises that hurt when broken and are hard to notice. Things that are obvious from the code (an initial value is stored as is, and so on) do not need one
- Code inside `#[cfg(test)]` does not go into the wasm
- Run with `cargo test` (everything), `cargo test -p game` (one crate) or `cargo test tick_turns` (only the names that contain the word)
- Since it compiles all of molt, the first run right after `ue.rs` changes takes 1 to 2 minutes. Rules that do not touch UE (calculation, judgment, surface data) can be split into a separate crate that does not depend on molt, and run with `cargo test -p name` to skip the wait
- Longer samples are at the bottom of `sample/src/arena.rs` (Shape Rush) and `sample/src/playground.rs` (UI Playground)

| Tool in `molt::mock` | What it does |
|---|---|
| `mock::reset()` | Empties the fake world. Call it at the start of each test |
| `mock::spawn()`, `mock::spawn_of("TypeName")` | Makes one object and returns its handle. Give it a type with `Spinner::from_raw(handle)`. Objects that go through `cast::<T>()` are made with `spawn_of` |
| `mock::destroy(handle)` | Removes the object. `is_valid()` is false from then on |
| `mock::set_time(seconds)` | Sets the clock. The rest of a `delay` runs when `molt::task::poll_tasks()` is called after that |
| `mock::set_paused(true)` | Acts as if the game is paused. Meanwhile, `set_time` only advances `delay_real` |
| `mock::set_key("W", true)` | Treats the key as pressed or released |
| `mock::set_return("ClassPath::FunctionName", &[slots])` | Decides what a UE function returns. Functions without one return 0 |
| `mock::calls()` | The record of the UE functions that were called (ClassPath::FunctionName, target, argument slots). Read an argument with `Type::read(&slots)` |
| `mock::logs()`, `watches()`, `timers()`, `binds()` | The record of logged lines, `watch!` values, timers that were set and delegates that were bound |
| `mock::alive_of("Class")` | The objects made with that name that are still alive |

The fake world holds only objects, locations, props and the record of called functions

| Thing | In the fake world |
|---|---|
| props | Readable and writable. The initial values written in `uclass!` are not applied; they start from 0 or empty. Set the values a test needs in the test |
| Location (`location`, `set_location`) | Readable and writable |
| UE functions | Only recorded; nothing happens. The return value is the `set_return` value or 0. `K2_DestroyActor` really removes the object and `new_object` really makes one |
| `spawn`, `add_component`, `load`, widgets | A handle is made. It has no content (no mesh, no look) |
| `begin_play`, `tick`, events | Not called automatically. Call the function directly from the test (`runner.on_touch(...)`) |
| Timers and delegates | Only recorded. They are not called when the time comes |
| `latent` | The wait is only recorded. Calling `mock::finish_latent()` ends everything that is waiting (with true). `mock::drop_latent()` makes it as if nothing was started (ends with false) |
| Collision, physics, BP, Subsystems, networking | None. Decide the answer UE would give with `set_return` |

### Running tests inside UE

The fake world of `cargo test` has no tick and no collision. Promises that only the real UE can check (it moves in tick, a trace hits a wall, a timer fires, the initial values of `uclass!` are applied) go into tests that run inside UE

For the `Spinner` in [Your first class](#your-first-class), write this in the same file

```rust
// editor_only! and the #[cfg(debug_assertions)] in with_classes! keep this out of packages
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
        // One real tick turns it by speed × dt
        fn spinner_turns_in_a_real_tick(self) {
            // Arrange: put a Spinner in the same world as this test (speed is the initial 90)
            let spinner = spawn::<Spinner>(*self, Vec3::ZERO).expect("spinner");
            // Act: advance the world by one frame of 0.1 s
            self.step(0.1);
            // Assert: it turned 9 degrees
            let yaw = spinner.get_actor_rotation().yaw;
            assert!((yaw - 9.0).abs() < 0.01, "yaw is {yaw}");
        }
    }
}

sample::with_classes!(Spinner, #[cfg(debug_assertions)] SpinnerChecks);
```

- Every fn without arguments and without a return value, in a class whose parent is `UeTest`, becomes one test
- For each test an empty world is made, one instance of the class is placed in it, and the function is called once. The world is thrown away afterwards, so nothing from the previous test remains
- Pass `*self` as the ctx of `spawn`. The object is placed in the same world as the test
- `self.step(seconds)` advances the world by one frame. `tick`, timers, physics and overlap events of the placed objects run here
- When an `assert!` fails, the test fails and the result shows the line and the message. A test that logs with `molt::error!` also fails. The next test still runs after a failure
- Run them in the editor, outside PIE. In the console: `molt.Test.Run` (all), `molt.Test.Run SpinnerChecks` (one class), `molt.Test.Run SpinnerChecks.spinner_turns_in_a_real_tick` (one test). They are also listed under `Molt.Rust` in the Automation tab of Session Frontend
- Without a window: `UnrealEditor-Cmd.exe <project>.uproject -ExecCmds="Automation RunTests Molt.Rust; Quit" -nullrhi -unattended -nosplash`. The exit code is not 0 when a test fails
- Wrapping the test class in `molt::editor_only! { }` and putting `#[cfg(debug_assertions)]` on its entry in the class list keeps it out of packages. List it the same way when you use `molt::module!`
- A longer sample is `ArenaChecks` in `sample/src/arena.rs`

| Thing | In a test inside UE |
|---|---|
| props | Hold the initial values written in `uclass!` |
| `begin_play` | Called when the object is placed |
| `tick`, physics, overlaps | Advance with `step`. One `step` is one frame. Its length goes up to Max Undilated Frame Time in World Settings (0.4 s by default); beyond that a Warning is logged and the world advances by that length. Call `step` several times to advance further |
| Timers | Advance with `step`. A timer starts counting at the end of the `step` after it was set. For a 0.5 s timer, put one `step` in between and then advance 0.5 s |
| What follows `delay`, `delay_real` and `next_frame` | Does not advance (it follows the start of the engine frame). To check what comes after the wait, move it into a function and call that directly |
| GameInstance | None (an empty world). Check code that relies on GameInstance Subsystems in PIE |

### Breakpoints

| Operation | What it does |
|---|---|
| `molt.Break playground.rs:259` | Stops on that line. The path can be just the tail. If the line has no code, it is placed on the first line with code within the next 10 lines. |
| `molt.Break game/src/lib.rs:32` | Each crate has a `lib.rs` (game, sample, molt). If the name matches several, it is placed in the package that becomes wasm (default: game), and the other candidates are written to the log. To place it in another crate, write the folder too, like `sample/src/lib.rs:32`. |
| `molt.Break` | Shows the placed lines and whether each one was placed. |
| `molt.Break.Clear [file:line]` | Removes a breakpoint. If nothing is written, removes all. Placed lines are kept in per-user settings and placed again on the next launch (until removed). |
| Continue (F5), Resume on the toolbar, Skip | Continue. Runs until the next placed line is reached. |
| Step Over (F10) | Stops on the next line. Does not stop inside called functions. |
| Step Into (F11) | Stops on the next line. Also stops inside called functions (the standard library, dependencies, and molt are skipped). |
| Step Out (Shift+F11) | Exits the current function and stops in the caller. |
| Stop on the toolbar, Esc in the PIE window, closing the window | Runs without stopping and ends PIE. |

- It only stops inside PIE. When it stops, PIE pauses, and a line appears in the Output Log and in the notification at the bottom right. Clicking the notification line opens that .rs in the IDE.
- When it stops, the "Rust Debugger" tab opens. (It can also be opened from Window > Developer Tools > Debug, even without stopping.) Top left is the call stack. Selecting a row shows its variables, and double-clicking opens the .rs. Rows in the standard library, dependencies, and molt are collapsed into one [external code] line. Bottom left is the list of placed breakpoints. Lines that could not be placed are shown in warning color, with the reason overlaid on the line. × removes one. Type `file:line` in the field above and press Enter to add one. Right is the variable tree (name, value, type). The call stack and variables also appear in the Output Log.
- How values appear: String and &str as "text". Vec and &[T] as [length] and elements (first 64). Option, Result, and enum as Some(5) and None. Tuples as (3, 2.5). UE objects (Actor, UserWidget, uclass! classes) as the object name. Expanding them shows the props added in Rust and BP.
- In a caller's frame, variables held in wasm locals cannot be read (only items in linear memory are shown). Values that cannot be read show the reason in <>.
- If a Rust call ends during a step, stop stepping and continue. It will not stop in an unrelated process in the next frame.
- While stopped, other Rust calls (UMG parts, timers, etc.) are not made and are skipped.
- It does not stop on lines reached from a UMG part's Tick or OnPaint (a Warning appears once). It does stop on lines reached from input, timers, actor Tick, or BeginPlay.
- It does not stop during a live instance replacement (a swap with a changed shape, or a BP compile). The replacement calls `begin_play` on the new instances again, so breakpoints placed there are passed through only at that time.
- While stopped, operations that end PIE on the spot (opening a level, new level, loading a layout) are not performed. No confirmation window appears; it shows in the notification at the bottom right. Continue or Stop first, then try again.
- A breakpoint that cannot be placed is not reported as "placed." The reason is shown instead. Examples: it is still the shared wasm the editor uses (the line table is stripped; building in this editor makes it placeable), the .rs was saved after the wasm build, or the file is not in the wasm. Placement is redone each time the wasm is swapped.
- The line table and variable info come from `debug = "full"` and `opt-level = 0` in `[profile.dev]` of `Cargo.toml`. Changing these makes breakpoints unplaceable and variables mostly unreadable. Breakpoints cannot be placed inside molt (`opt-level = 3`, `debug = false`).
- Not available: writing values, evaluating expressions, conditional breakpoints. Contents of HashMap and similar show as the struct.

### Hot reload

1. Save a `.rs` or `Cargo.toml` in the `Molt` folder. It starts without touching the editor, even during PIE.
2. cargo runs. If it passes, the wasm is swapped at the start of the next frame.
3. Only the wasm that passed the swap is copied to `Molt/game.wasm`. `LogMolt: reloaded: total ... ms` appears in the Output Log, with a notification at the bottom right.

To run without waiting for a save, use `molt.Build` in the console. The editor also builds once at startup.

When the class parent, props, widgets, or fns (the shape) change:

- Only classes whose shape changed are recreated. Instances (placed in the level, during PIE, and BP children) are placed again into the new class. The log shows `reinstanced N class(es)`.
- Prop values are kept. Added props get their initial value.
- Instances in a running game (PIE) get `begin_play` called again when they are placed again (UE calls BeginPlay on the replaced instance). In a class whose `begin_play` spawns things or adds components, return early when the props already hold what it made. Otherwise the same things exist twice.
- Timers and delegates move to the new objects. Those for functions removed from fns are unbound, and one Warning line appears.
- Instances of a class removed from the wasm remain but do nothing (a Warning appears).

| What you change | With the editor open |
|---|---|
| Function bodies, props (struct, array, map, and list-choice types too), fns, events, `ulibrary!` functions, adding and removing classes, changing the parent | Yes |
| The C++ side (`MLT_HOST` entry points, your own UCLASS) | Needs a C++ build |
| Creating structs or UENUMs in Rust | Not available ([Not supported](#not-supported)) |

| What happened | What happens |
|---|---|
| cargo fails | Nothing is swapped, and the previous behavior continues. The error is in the LogMolt `cargo:` lines and the notification at the bottom right. |
| The incoming wasm cannot be read, or its version differs | It is not loaded, and the previous wasm keeps running. |
| panic, out-of-range read/write, call too long | Stops inside the wasm. UE does not crash. Calls that arrive later in that frame are discarded, and it continues from the next frame. Props written before the stop are kept. |

While a file named `.molt-hold` exists directly under the `Molt` folder, saving does not auto-build. When it is deleted, one build runs if there was a save during that time. Use this while rewriting many files in a row (for example, when having AI write code).

`-game`, which starts only the game without opening the editor (`UnrealEditor.exe <.uproject> -game`), also watches saves, builds, swaps, and copies to `Molt/game.wasm`. The differences from the editor:

| Item | Editor | `-game` |
|---|---|---|
| Build at startup | Does not hold up startup; swaps when it finishes | Waits for it to finish before the Rust classes are created. The current source runs from the first frame. The log shows `loaded at startup (cargo ... ms, built before the classes were created)`, or `startup build: the shared wasm is up to date` when nothing changed |
| A save that changes the shape | Places the instances again and swaps | Not swapped. The log shows `the shape of a Rust class changed ... Restart to run it`, with the same message at the top left of the screen. It is applied at the next start |
| Messages | Notification at the bottom right and the status bar | LogMolt and text at the top left of the screen |
| Rewriting `ue_project`, `molt.GenBindings`, breakpoints | Available | Not available |

- If the build at startup fails, the game starts with `Molt/game.wasm` (the code before your changes). The log shows `the startup build failed. The shared wasm runs`, and the screen shows it at the top left
- During the build at startup, the window appears later by the time cargo takes (under a second when nothing changed). Turning off Build On Startup in the preferences skips the wait
- The editor and `-game`, or several `-game` processes, can run at the same time. Before copying to `Molt/game.wasm`, the cargo output is checked for a later rebuild, and if there was one, nothing is copied and the shape file is not written either (the log shows `the shared wasm was not written: another build finished after this one`). The side that built later does the copy
- `-game` also keeps the shipping wasm up to date in the background. It starts after 15 seconds and stops if the game is closed before it finishes. The next UE that starts (the editor or `-game`) checks at startup and builds it
- After a save that changes the shape, `Molt/game.wasm` stays built from the source before that save until the game is restarted. If the shipping wasm is built in the background during that time, only it comes from the new source. Commit after restarting and seeing `loaded at startup`

### Driving it from scripts or AI

These let you run "edit, wait, read the result" without looking at the editor. Files are written to the project's `Saved/Molt`.

| Entry point | What it does |
|---|---|
| `LastReload.json` | Written on every build and swap. One round is done when `seq` has advanced and `result` changes from `building` to `reloaded`, `build_failed`, `apply_failed`, or `tool_missing`. `diagnostics` holds cargo errors and warnings (`location` is file:line:column), and `reinstanced` holds the classes that were reinstanced. |
| `molt.Dump` | Writes `State.json`: the Rust classes (parent, kind of parent, fns, props, events, options) and the Blueprints that inherit them (compile status). |
| `molt.BpToRust <Blueprint path or folder>` | Writes the Blueprint in Rust to `BpToRust/<Blueprint name>.rs`: functions it can write get their bodies, the others get `todo!()` with the steps as comments ([Rewriting a Blueprint in Rust](#rewriting-a-blueprint-in-rust)). Without the editor: `-run=MLT_BpToRust -Blueprint=<path>`. |
| `molt.Props [words ...]` | Writes `Props.json`: the live Rust objects (Rust classes and the Blueprints that inherit them) and the current values of their props, per World. The PIE server and clients are listed as separate Worlds (`kind`, `net_mode`, `pie_instance`). With words, only objects whose name, label, class or Rust type contains one of them. Actors also get `location`. Up to 2000 objects at a time (beyond that, `truncated`). |
| `molt.BpCompare <Blueprint path> <Rust type> [seconds] [event ...]` | During PIE, runs a Blueprint and the Rust class that rewrites it, compares them, and writes `BpCompare.json` ([Rewriting a Blueprint in Rust](#rewriting-a-blueprint-in-rust)) |
| `molt.Test.PIEStart`, `molt.Test.PIEEnd` | Start PIE in a new window, or end it. The log shows `molt.Test: PIE started` / `ended`. |
| `molt.Test.Compile <BP path>` | Recompiles a Blueprint. The log shows `molt.Test: compiled <path> status=<status>`. |
| `molt.Test.Options <placed actor label> <UE name of the prop>` | Builds the list the Details panel shows, the same way, and logs it: `molt.Test: options <name> = a,b,c`. |

### Rewriting a Blueprint in Rust

In the console, run `molt.BpToRust /Game/Folder/BP_Name` (give a folder to do every Blueprint in it). The Blueprint, written in Rust, appears at `Saved/Molt/BpToRust/<Blueprint name>.rs` in the project. That is outside the workspace, so writing it does not start a build. To use it, copy it into `game/src`, add a `mod` line in `lib.rs`, and list the class in `module!`.

What the output holds

| Part | How it is made |
|---|---|
| The parent, props, fns and events of `uclass!` | Copied from the Blueprint by machine. props are the names, types and default values of the variables, plus the components; fns are the shapes of the events and functions; events are the event dispatchers |
| Function bodies | When every node in a function can be written, the Rust body is written. If even one node cannot, the body is `todo!()`, and the reason it stopped (`not written by machine:`) and the steps of the graph stay as comments |
| The component tree | Becomes a function named `build_components`. Each component is added with `add_component_with`, with the settings changed in the Blueprint (mesh, collision settings, location and so on) |
| A Blueprint function library | It becomes `ulibrary!`. The functions take no `self`; their first argument is `world_context` (the hidden WorldContext of the Blueprint). A call to one of its own functions becomes `Self::name(world_context, ...)` |
| Construction script | Becomes a function named `construction_script` |
| The top of `begin_play` | Lines that call `build_components`, bind the component events, and call `construction_script`, in that order. If the Blueprint has no BeginPlay, a `begin_play` is added |
| Timelines | The keys of the tracks become `const`s, the current time becomes props, and the functions `name_play(forward, restart)`, `name_stop()`, `name_set_new_time(time)`, `name_update(time)` and `name_finished()` are made. With event tracks there is also `name_events(old, new, forward)` and a function for each track. A track value read after Finished or after an event track also becomes a prop (the value of the last Update, as in the Blueprint). It moves with `play_timeline` |
| Replicated variables and RPCs | Replicated and RepNotify variables become `=> replicated(condition, notify = function)` on the props; events set to Run on Server and the like become `server`, `client` or `multicast` fns (`unreliable` unless Reliable is on). An Actor or component with Replicates on gets `replicated` on the class line |
| Macros that keep state | DoOnce, FlipFlop and Gate each add one bool prop per macro (`do_once_1`, `flip_flop_1`, `gate_1`). MultiGate adds two (`multi_gate_1_data`, `multi_gate_1_started`) |
| Inherited values | Parent properties whose class default this Blueprint changed (variables of a parent Blueprint, and C++ properties that can be edited in the Details panel) are listed in `defaults { ... }` as UE text |
| An interface Blueprint | Does not become a class. The file holds only comments on how to use it (the `implements` line, and calling it with `bp_fn!`). Keep the interface as a Blueprint |
| Initial value of a struct variable | Only the members that differ from the UE default are written (`IntPoint { x: 3, ..Default::default() }`). A value with a member that points at an asset or a class (a data table row handle), and a value of a struct whose members are not in `ue.rs` (SlateColor), is written in `defaults { ... }` as UE text. When a member that cannot be written as an expression (enum, object, array and so on) differs from its default, the Blueprint's value stays in the comment at the end of the line |
| Initial value of a map or set variable | The items set in the Blueprint are written as `HashMap::from([...])` or `vec![...]` (item types as for arrays) |
| Initial value of an array variable | The items set in the Blueprint are written as `vec![...]` (arrays of numbers, bool, strings, soft references and structs that are in `ue.rs`). Arrays of other types start empty, with the Blueprint value left in a comment |
| The head of the file | The parent, interfaces, components, input nodes and timelines, the number of functions written (`written by machine: 7 of 7 functions`), and the result of `cargo check` |

After writing, the output is run through `cargo check` on the spot. Only the functions that did not pass go back to `todo!()`, with the compiler's line and the text of that line as the reason. The body the machine wrote stays as a comment too (`what the machine wrote`), so that one line can be fixed and put back. When the head says `cargo check: passed`, the file compiles as it is. The first run takes about a minute to compile molt; later runs take a few seconds. `molt.BpToRust <path> -nocheck` (`-NoCheck` for the commandlet) skips it.

Nodes the machine writes

| Kind | The shape in Rust |
|---|---|
| Calls to UE functions | The same function in `ue.rs`. Among math nodes, add, compare, Lerp, Abs and the like become Rust operators; divide becomes `bp_divide` (dividing by 0 gives 0, as in Blueprint) |
| Reading and writing variables | Own variables are `self.name().get()` and `.set()`; variables of the parent or of another object are `ue_prop!` |
| Branch, Sequence, Switch (enum, int, string) | `if`, statements in order, `match` |
| Cast | `cast_ue::<T>()`. To a class made in Blueprint: `cast_class::<nearest UE type>("class path")` |
| ForEachLoop, ForLoop, WhileLoop, the With Break variants, reverse ForEach | `for`, `while`. Break leaves that loop with `break 'loop_1` |
| DoOnce, FlipFlop, Gate | An `if` on the prop. Reset, Open, Close and Toggle write the prop |
| MultiGate (in the event graph) | Props keep which outputs already ran, and a `match` on the chosen number. StartIndex, IsRandom, Loop and Reset follow the same rules as the Blueprint |
| Make, Break, split struct pins, Select, Make Array | A struct expression, a field read, `if` or `match`, `vec![]` |
| Format Text (with the format written on the pin) | `format!` |
| Array Length, Get, Contains, Find, Identical, Random Array Item, Add, Add Unique, Insert, Set Array Elem, Append, Remove Item, Remove Index, Clear | `Vec` operations. Nodes that change the array only when it is a variable |
| Set Add, Add Items, Remove, Contains, Length, To Array, Clear | `Vec` operations (a set is held as a `Vec`). Nodes that change the set only when it is a variable |
| Map Add, Remove, Find, Contains, Keys, Values, Length, Clear | `HashMap` operations. Nodes that change the map only when it is a variable |
| `++`, `--` (Increment Int and the like), Set (by ref), Assign inside a macro | One line on the variable (`self.n().set(i32::wrapping_add(self.n().get(), 1));`). A local variable inside a macro is a prop in the event graph (`macro_local_1`) and a `let mut` at the top of the function in a function graph (as a Blueprint keeps them) |
| To Text (integer, float, string, name) | `KismetTextLibrary::conv_int_to_text`, `conv_double_to_text` (digits and grouping are the defaults of the Blueprint node), `String::from` |
| Vector × number, a number wired into a vector pin | `(v * n)`, `Vec3::new(n, n, n)` |
| A pure node that reads a random stream | `{ let pure_out = ...; self.seed().set(pure_out.1); pure_out.0 }`. The advanced stream is written back to the variable before the value is returned |
| A C++ function that is not in `ue.rs` (when its outputs and return value that cannot cross are not wired anywhere) | `bp_fn!` with the class path and the name |
| Functions and custom events of this Blueprint | `self.name(...)`. RPC events are `rpc!(self.name(...))` |
| Functions of another Blueprint | `bp_fn!` |
| A call to the parent's function (Parent: Name) | `parent_fn!(self, "parent path", "Name", (arguments))`. When the parent is a C++ class and the event has no body (BeginPlay and so on), nothing is written (the call does nothing) |
| When the parent is a Blueprint | A `blueprint_parent!` line is put at the head of the file. When the Blueprint has no BeginPlay and the tool adds `begin_play`, a line that calls the parent Blueprint's BeginPlay is added too |
| Set Members in Struct | Takes a copy of the struct, changes only the members whose pins are shown, and writes it back to the variable the input was reading. When the input is an item of an array variable (Get (a ref)), it replaces that item in the array and writes the array back to the variable |
| Nodes that get a subsystem (Get EnhancedInputLocalPlayerSubsystem and so on: GameInstance, World, LocalPlayer and Engine subsystems) | `bp_fn!(Object::NULL, "/Script/Engine.SubsystemBlueprintLibrary", "GetLocalPlayerSubsystem", (Some(self), load::<Object>("class path")) -> Option<Type>).flatten()`. It calls the function UE expands this node into, with the same arguments. Editor subsystems are not written |
| A struct value written on a pin (vector, rotator, color and transform, and the structs in `ue.rs`) | `Type { field: value, ..Default::default() }`. Fields that are not written are the UE defaults, and only the fields that differ from the Rust defaults (0, false, empty) come out |
| A function with 2 to 4 outputs | A fn that returns a tuple (`-> (bool, Vec3)`). The Return node is `return (value, value);`, and callers read the output pins as the elements of the tuple (`.0`, `.1`) |
| Get Class Defaults | `ue_prop!(the object of class_default(class), "class path", "Variable", Type).get()`. Both a class picked on the pin and a wired class (a variable that holds a class) are written |
| Get Data Table Row | Reads `table_row::<RowStruct>(table, row name)` and goes on with an `if`: Row Found when the row exists, Row Not Found when it does not. When the row does not exist the output is the zero value |
| Async nodes (AI Move To, Play Montage, Async Save Game to Slot and the like, whose outputs fire later) | Calls the factory function by name to make the proxy object (`bp_fn!`), turns what follows each output into a function of this class and `bind`s it, then calls `Activate`. The added functions are listed in `fns`, and their arguments are the values that output passes |
| Async Load Asset, Async Load Class Asset, Async Load Assets | Waits for `load_async` inside `spawn_task`, then calls what follows Completed (it becomes a function named `load_asset_completed(loaded)`). What follows right after the node goes on without waiting. Async Load Assets: it loads the list one at a time in order (a Blueprint starts them together). The resulting list is the same, and what could not be loaded stays in it as an empty object |
| Soft reference variables and pins | `String` (the path it points to). It passes as it is to UE functions that take a soft reference (Load Asset Blocking and the like) |
| Disabled nodes | The execution wire passes straight through (the same as the Blueprint compiler). A custom event with nothing wired becomes an empty function (its name can still be called). Disabled events (the faded BeginPlay and Tick that UE puts in a new Blueprint) are not written as functions |
| Call, Bind, Unbind and Unbind All of an event dispatcher | `self.name(...)`, `obj.bind("Name", self, "rust_fn")`, `obj.unbind(...)`, `obj.unbind_all("Name")` |
| Call of an event dispatcher of another Blueprint | `call_event!(obj, "class path", "Name", (arguments))` |
| Calls to interface functions (Message nodes), Does Implement Interface | `bp_fn!(obj, "interface path", "Name", (arguments))`, `obj.implements("path")` |
| Interfaces this Blueprint implements | `implements { ... }` after the class line, and fns with the names of the interface functions |
| Add Component | `add_component_at` (with a place), `add_component_with` |
| Spawn Actor from Class | `spawn_class`. When a variable is wired to the class pin, its value is passed. With Expose on Spawn variables it becomes `spawn_class_with` |
| Create Widget, Construct Object from Class | `create_widget_of`, `new_object_of`. Expose on Spawn variables are set on the line after it is made |
| Set Timer by Event (the event is one of this Blueprint with no inputs) | `self.set_timer("function", seconds, looping)`. When the handle is used it becomes `self.set_timer_handle(...)`, and nodes that take the handle (Clear and Invalidate Timer by Handle, Is Timer Active by Handle and so on) become the `KismetSystemLibrary` functions |
| A function with a by-reference input (when the input pin reads a variable) | A line follows that writes the returned value back to that variable (a Blueprint changes the variable itself) |
| Delay, Latent functions | `delay(...).await`, `latent(|info| ...).await`. Everything after it is wrapped in `spawn_task(self, async move { ... })`. What is wrapped runs from the wait to the end of its block (inside a Branch, a Switch or a DoOnce). The steps before the wait run at once, when the function is called. A wait inside an output of a Sequence ends with that output, and the next output runs without waiting (as in a Blueprint). A wait inside a for or a while wraps from the head of that statement to the end of the function |
| Timeline (float, vector, color and event tracks; Play, Play from Start, Reverse, Reverse from End, Stop, Set New Time; looping; auto play; length set to the last keyframe) | The functions in the table above. One that plays by itself is started at the top of `begin_play` |
| A loop made by wiring execution back to an earlier step | Everything from the step the wire comes back to is wrapped in `'wire_1: loop { ... }`. The wire back becomes `continue 'wire_1;` and the end of a path becomes `break 'wire_1;` |
| Collapsed graphs, other macros | Expanded in place |

What is not written (the function becomes `todo!()`)

- Call of a delegate declared in C++.
- The Direction output of a Timeline, track values read from another event that is not wired to the Timeline, curves with weighted tangents, and the functions of the Timeline component (Set Play Rate and the like).
- MultiGate inside a function graph (a Blueprint forgets which outputs ran when the function returns), and a loop made by wiring execution back from inside a Sequence output, a loop body or a switch to a step outside it (a Blueprint runs the remaining Sequence outputs later, once for every time it went back, which does not match a Rust `continue`).
- A wait inside a function that returns a value, and a call to the parent's function in a Blueprint whose parent is a Rust class.
- Set Members in Struct given an item of an array that is not a variable, such as a return value (a Blueprint changes the item in place), and Get Class Defaults that reads the defaults of the Blueprint being converted (after the move to Rust, write the initial value of the prop).
- Get Data Table Row whose row struct has no Rust type (for example a wired table whose output is not connected to anything).
- What follows an output of an async node when it reads an output of a step before that node (what follows becomes a separate function; put the value in a variable and it can be read).
- Writing to a by-reference input of a function (a Rust fn cannot change the caller's variable), reading a value of an async node's output whose enum is not in `ue.rs` (Movement Result of AI Move To; it is written when the value is not read), nodes that read the value of an Enhanced Input action
- Format Text with a wired format, and Set Array Elem with Size to Fit on.
- Input nodes (keys and input actions). They are not written as entries and are listed at the head of the file as `// input:`. Ask `key_pressed` in tick, or keep the input on the UE side and call a fn from there.
- Functions that are not in `ue.rs` (the reason is in `molt/ue_skipped.txt`).

Where the shape differs from the Blueprint

| Blueprint | The Rust that is written |
|---|---|
| Component tree and construction script | Built and run at the top of `begin_play`. It is not built yet when placed in the editor |
| Delay | When called again while waiting, a Blueprint drops the later call. The Rust waits once per call |
| Writing a RepNotify variable | A line that calls the OnRep function follows the write. A Blueprint's Set w/ Notify calls OnRep on the spot, while Molt's `notify` is called only where the value arrives |
| Format Text | Numbers come out the Rust way. A Blueprint writes 1000 as "1,000" |
| Set Timer by Event | Setting two timers on the same event: a Blueprint runs both when the handles go to different places. The Rust keeps only the later one (one timer per function) |
| A function with five or more outputs, or an output whose type is not in `ue.rs` | It is written with no return value, and the Blueprint's outputs stay as a comment. For an override of a parent's function or an interface function, the fn name gets `_impl` at the end and calls by that name do not reach it (a tuple of a Rust fn has up to 4 values) |
| Defaults of variables that hold a class or an asset | They cannot be written on the props line, so they are written in `defaults { ... }` as UE text (the props line stays None) |
| Create Widget | The Owning Player pin is not used; the object itself is passed |
| Set | Held as a `Vec`, in the order items were added |
| Reading an output of another event | A Blueprint reads the value from the last time that event ran. The Rust keeps it in a prop (`last_<event>_<pin>`), copied at the top of the event that sets it |
| Map | Held as a `HashMap`. The order is not the order items were added (Keys, Values and ForEach differ from the Blueprint) |
| Events and functions with an input whose type cannot cross to Rust | The fn leaves that input out, and a note stays. A function whose body reads that input is not written |
| A Blueprint whose parent cannot be the parent of a Rust class (an editor-only class) | The top of the file says to keep it as a Blueprint |
| Names | When a variable and a function collide, the function gets `_fn`; when two variables collide, the later one gets `_2`; Rust keywords (`box`, `type` and the like) get a trailing `_` |
| Something with no Rust type (a class made in Blueprint, for example) | Taken as the nearest parent that has a type; the Blueprint type stays at the end of the line |
| Assets passed as text | Assets named in `load("path")` and in the values of `add_component_with` are not packaged unless something else references them. Add them to Additional Asset Directories to Cook in Project Settings |

How to read the steps of a function that became `todo!()`

```
// BP: EventGraph / Open Door
//   not written by machine: the timeline Door Control: a curve has weighted tangents (molt::curve_value does not follow them)
//   1. Door Control (Timeline: molt::play_timeline)(New Time = 0.0) <- Play
//     Update:
//       2. Set Relative Location [SceneComponent::K2_SetRelativeLocation](Target = Door, New Location Z = Lerp(A = Closed Position Z, B = ..., Alpha = [1].New Track 0), ...)
```

- A line is `number. node title [Class::Function](input = value)`. A value is the expression wired in, a variable name, an output of an earlier step (`[1].New Track 0`), or the default value of the pin.
- A node whose execution splits continues indented under each exit. A wire back to a step already visited is `-> number`.
- `[Class::Function]` is the UE function name. In `ue.rs` it is snake_case without a leading `K2_`. A function of this same Blueprint is `[self.name]`.
- In the step comments, macros and collapsed graphs appear by title only.

For the door Blueprint of the engine template (component tree, construction script, Timeline, overlap events, Add Component), all 7 functions were written. The output was put into a game without any hand edits and run side by side with the original: the meshes it builds are placed the same, the open and closed positions are the same, and so are the panel positions when the door is set to two panels.

A Blueprint that gathers replicated variables, RPCs, DoOnce, FlipFlop, Gate, Format Text, map, set, array, a loop with Break, Set Timer by Event, Construct Object, Spawn and Construct from a class variable, Expose on Spawn, Bind, Call, Unbind and Unbind All on an event dispatcher of another Blueprint, calls to interface functions, timer handles (set, ask, clear by handle), and MultiGate (with Reset), Set Members in Struct, Get Class Defaults and Get Data Table Row (with a row struct made in the editor), an async node (Async Save Game to Slot) and Timelines (one that loops and plays by itself; vector, color and event tracks; Set New Time), a loop made by wiring execution back, Create Widget, and soft reference variables with Async Load Asset and Async Load Class Asset had all 39 of its functions written. Calling the same events in the same order on the original and on the output left every variable with the same value. A child Blueprint that overrides a function of its parent Blueprint and calls the parent with a Parent node also returned the same values after it was written. This was run on one machine; behaviour across the network has not been looked at.

To move step by step without deleting the Blueprint, make the Rust class, change the Blueprint's parent to it, then move the functions to Rust one at a time and delete them from the Blueprint graph. The Blueprint stays as a shell that holds the Details panel values and the references from other assets.

To check by running that the rewritten Rust gives the same result as the original Blueprint

- During PIE, `molt.BpCompare /Game/Folder/BP_Name RustTypeName`. It makes one of each (an Actor is placed, a component is put on an empty Actor, a widget is created and added to the viewport, any other UObject is just created), calls the same events in the same order, and compares the Blueprint variables with the props of the same name. The result is one log line and `Saved/Molt/BpCompare.json`.
- It calls every event and function written in the Blueprint that has no inputs, in name order. Names after the two arguments call only those, in that order. Write the ones with inputs with their values, as `TakeHit(5)` or `MoveTo((X=1,Y=2,Z=0),true)` (no spaces; values are written the way the Details panel copies them). The same values go to both the Blueprint and Rust. Return values and outputs are compared too, and show up under the name `(returned)` when they differ. A number is the seconds to wait after the calls (1 by default; it waits for what follows Delay and timers).
- The result is written after the wait. `result` is `running` from the moment the command is given, and becomes `same`, `same_but_incomplete`, `different` or `destroyed` at the end. When the command refuses to compare (no game is running, not found, the two are different kinds, an abstract class, a class that can only be created inside a certain object such as an AnimInstance), `refused` and the reason (`why`) are written at once. `seq` goes up with every run (a running number while the editor is open).
- It compares after every call, so the first event and variable that differ go into `first_difference`. The log says `same`, `same as far as compared, but not everything was compared` (an event could not be called or a variable is missing in Rust), or `different ... first after <event>: <variable>`.
- Names are matched ignoring case, spaces and `_` (`Split Door` and `split_door`). When the Rust class has a Blueprint as its parent (`blueprint_parent!`), the variables of the parent Blueprint are compared too. For variables that point to objects, only whether they point to the same kind of object is compared. Decimals allow for the difference in width.
- Maps and sets are compared without regard to order. When no names are listed, interface functions the Blueprint left empty (absent in Rust) are not counted.
- The two are placed apart, so logic that depends on location differs by that much. Logic that draws random numbers differs too. For a widget, the Rust class has no designer tree, so logic that reads its parts differs. Things that only have events the engine calls, such as StateTree tasks and notifies, are compared by their initial values only. Player input and logic that goes on only when something else calls it are not driven by this tool. Functions that take an object as an argument cannot be called (the value cannot be written as text).

### Settings

| Location | Item | Default | Contents |
|---|---|---|---|
| Project Settings | Enabled | On | When off, wasm is not read and Rust classes are not created. If a level is opened while it is off, Rust class instances placed in it are removed from the level. Do not save in that state. |
| | Workspace | `Molt` | Folder containing Cargo.toml. If there is no Cargo.toml there, the plugin template is copied at startup. If you place Cargo.toml yourself first, nothing is copied, and molt and sample do not come either. |
| | Package | `game` | Package to build as wasm. Its name becomes the name of the wasm and the shape file. |
| | Shared Wasm Dir | `Molt` | Folder for the wasm shared by everyone. Changing it means it is not included in the package, so do not change it. |
| | Call Time Limit Seconds | 5 | Seconds before a single Rust call is stopped. 0 means no limit. |
| | Binding Classes | `*` (all) | UE classes, structs, and enums written to `ue.rs`. Narrowing it makes the first compile, and the compile right after `ue.rs` changes, shorter. |
| Editor preferences (per person) | Build On Save | On | Auto-build on save |
| | Build Delay Seconds | 0.1 | Seconds to wait after saves stop |
| | Build On Startup | On | Build once at startup |

Both are in Plugins > Molt. Even with both builds turned off, it runs with the wasm in `Molt` as is. People who do not have Rust installed do not need to change anything: when cargo is not found, nothing is built and no notification appears (one line in the log; they cannot change the code).

### Not supported

Not built:

- Platforms other than Win64, including consoles. (The package is built without JIT, but it is not a target.)
- Placing it on the engine side (`Engine/Plugins/Marketplace`). Put it in the project's `Plugins`.
- Rust classes whose parent is a child of UserWidget (CommonUI widgets, ...).
- Making a FastArray (FFastArraySerializer) in Rust. Make it as a C++ USTRUCT and use it as a prop type. A replicated Rust `Vec` prop is compared as a whole even when one element changes.
- Dedicated Server builds.
- Map keys of float or struct. Arguments of an `options_enum!` type in fns, and arguments returned by reference.
- Creating structs or UENUMs in UE from Rust. props and fns can use the UE structs and enums in `ue.rs`. Write list-choice values with `options_enum!` in [Props chosen from a list](#props-chosen-from-a-list) (UE sees a string). Make UENUMs and structs in C++ or in the editor when you need them.
- Key, mouse movement, and hover events on UserWidget.
- Rust classes whose parent is a WBP.
- A way to cancel async.
- Swapping wasm in packaged builds.
- Avoiding an engine ensure when an Anim Blueprint or Control Rig compiles. If a BP that uses a Rust class with a native parent depends on one of them, that compile logs an ensure once. Nothing else changes.

## 5. Building and shipping

### How the outputs relate

![Source and generated outputs](figures/build-artifacts.svg)

| Output | When it is made | Location | Under version control |
|---|---|---|---|
| `ue.rs`, `ue_skipped.txt` | When `molt.GenBindings` is run. Not run automatically. | `Molt/molt` | Yes |
| `ue_project` | When this project's types change (at startup, after Live Coding, when a struct or enum asset is saved) and on `molt.GenBindings` | `Molt/ue_project` | Yes |
| cargo output | Saving `.rs` or `Cargo.toml`, startup of the editor and `-game`, `molt.Build` | `Molt/target` | No |
| Shared wasm, shape file | When a swap passes. In `-game`, also when the wasm built at startup loads | `Molt/game.wasm`, `game.shape` | Yes |
| Shipping wasm | The editor and `-game` in the background (15 s after the shared wasm changes), `molt.BuildRelease`, the start of package cook. The Shipping one is built at the same time | `Molt/game.release.wasm`, `Molt/game.shipping.wasm`, `Molt/game.release.hash` | Yes |
| C for the package | Before the C++ build of the package (the uplugin's PreBuildSteps runs `Tools/MakeW2C.py`) | `Intermediate/MoltW2C` | No |
| Plugin DLL | Project build | Plugin's `Binaries` | |

- The shared wasm and shape file are written by a running UE (the editor or `-game`), and only with a wasm it loaded and ran. Running `cargo build` in `Molt` alone does not change them
- If you change Binding Classes, export and then build (as separate steps).
- The editor's cargo runs with dev settings (no optimization, line table and variable info included). When copying to the shared wasm, the line table and variable info (`.debug_*`) are stripped. Since it is not optimized, heavy Rust loops run about 13 times slower. For shipping, use `game.release.wasm` built in release.
- For team use, put the `Molt` folder under version control. People without Rust can run with that wasm too.

### Shape files

A text file (`.shape`) that describes only the shape of Rust classes. Rust classes only exist after the wasm is read. So when the wasm is missing, broken, or a different version at startup, the assets that point to the classes come loose (WBP and BP lose their parent and show None, and placed level instances are deleted). Saving in that state cannot be undone. If the shape file exists, the classes are still created and the assets can be read as they were. Functions do not run until the wasm can be read.

Do not edit by hand. The editor writes it to match the wasm at startup and whenever a swap passes.

| Order | File read at startup | When it can be read | Log (LogMolt) |
|---|---|---|---|
| 1 | `Molt/game.wasm` | Classes are created and run | `loaded at startup` |
| 2 | `Molt/game.shape` | Only classes are created | Error `the shared wasm could not be loaded (...). The Rust classes were created from ...` |
| 3 | Shipped shape file (`Rust/sample/sample.shape` in the plugin; the shape of the sample classes) | Only sample classes are created. The editor then runs the first build. | Warning `there is no shared wasm yet (...)` |
| 4 | None of the above | No Rust classes. Do not save levels, BPs, or WBPs that use Rust classes. | Error only when wasm exists but cannot be read |

### Editor vs packaged builds

| Item | Editor (PIE, `-game`) | Packaged build |
|---|---|---|
| wasm | Reads `game.wasm` at startup; after that, saves swap it. `-game` builds at startup and then reads ([Hot reload](#hot-reload)). | The wasm built into the EXE. Does not read wasm files or shape files. |
| Overlong call | Stopped at 5 seconds by default | Not stopped |
| Breakpoints | Available in PIE | Not available |
| Widget name contract check | At WBP compile and at swap | Not done |
| `ue.rs` export and checks | Available | Not available |
| Log | Appears in LogMolt | Development: appears. Shipping: does not appear. |
| Launch argument `?game=` | Works | Development: works. Shipping: does not work. |
| Save location | `Saved/SaveGames` in the project | Development: `Saved` in the staging folder. Shipping: `%LOCALAPPDATA%\<project name>\Saved` |
| Mesh collision | Not available until mesh compile finishes (first few frames) | Available from the start |

When you want to confirm behavior from outside in Shipping, leave a mark such as a save file instead of logs (Shape Rush's `-MltDemo` does this).

Include or leave out Rust code by build kind (like UE's `WITH_EDITOR` and `UE_BUILD_SHIPPING`)

| How to write | Builds that include it |
|---|---|
| `molt::editor_only! { ... }` | The editor only (PIE, `-game`) |
| `molt::not_shipping! { ... }` | The editor and packages other than Shipping. Not in Shipping |
| `if !molt::SHIPPING { ... }` | Same. For branching inside an expression |

- In builds that leave it out, the code is gone entirely (not compiled, no strings left in the EXE). Statements, fns and impls can go inside
- Functions listed in a uclass!'s fns or commands still need a body in Shipping. Wrap the body, not the function
- The Shipping wasm (`Molt/game.shipping.wasm`) is built automatically at the same times as the shipping wasm. The package build picks one by configuration

### Packaging steps

On top of the usual UE steps, step 1 below is added. Nothing else needs installing (wasm2c is built from the bundled wabt source with MSVC on the first package build, which takes about a minute, and Python uses the one included with UE).

1. If there are WBPs or BPs loaded by string path, or structs and enums made in the editor that only Rust uses, put their folders in Directories to Always Cook. To include the samples, add `/Molt/ShapeRush`, `/Molt/UIPlayground`, `/Molt/ClassGallery`.
2. Package the project.

```txt
<Engine>\Engine\Build\BatchFiles\RunUAT.bat BuildCookRun -project=<.uproject> -noP4 -platform=Win64 -clientconfig=Development -build -cook -stage -pak -stagingdirectory=<output folder>
```

What happens during the package build. Lines appear in the package output (UAT log) prefixed by `Molt:` and `wasm2c:`.

- Before the C++ build, the plugin's PreBuildSteps builds the release wasm (`cargo rustc --release --crate-type cdylib`; building only the wasm lets the optimizer work across crates), and converts it to C with `wasm2c` (`Intermediate/MoltW2C`). The C++ build compiles that into the EXE.
- On machines without Rust, and when cargo fails, the `Molt/game.release.wasm` under version control (`game.shipping.wasm` for Shipping) is converted to C (a Warning appears). If that is missing too, the build stops. An editor with Rust keeps `game.release.wasm` in step with the sources in the background (Editor Preferences: Build Release In Background). `molt.BuildRelease` and the start of cook also create it.
- When `game.release.wasm` was not built from the current Rust sources, `Molt: warning: the committed ... was built from older Rust sources` appears. Packaging does not stop and ships the older Rust behavior. On a machine with Rust, open the editor and wait a moment or run `molt.BuildRelease`, then check in `game.release.wasm` and `game.release.hash`.
- In a project without a Rust workspace (`Molt/Cargo.toml`), nothing is done.
- A packaged game creates the Rust classes once all modules are loaded, before the engine initializes. Assets loaded during engine initialization (such as a WBP another plugin loads early) can still use a Rust class as their parent.

When writing Directories to Always Cook directly in `Config/DefaultGame.ini`:

```txt
[/Script/UnrealEd.ProjectPackagingSettings]
+DirectoriesToAlwaysCook=(Path="/Game/UI")
```

The screen shown in Shipping is set in `[/Script/EngineSettings.GameMapsSettings]` in `Config/DefaultEngine.ini`. Either write a default GameMode such as `GlobalDefaultGameMode=/Script/MoltGame.PlaygroundMode`, or write in `GameDefaultMap=` a level that has a GameMode Override. To avoid making a level, `GameDefaultMap=/Engine/Maps/Entry.Entry` together with a default GameMode is fine. (Both forms were checked in Shipping.)

Before shipping, launch the packaged EXE once and check that the Rust side works.

### What goes into the package

![Shipped files and files read at startup](figures/package-startup.svg)

| Item | How it is included | Location (staging) |
|---|---|---|
| wasm (converted to C) and the wasm2c runtime | Built into the game EXE | No file |
| wabt `LICENSE` | Included automatically | Under `<project name>/Plugins/Molt/Source/ThirdParty/wabt/` |
| WBP, BP, and levels whose parent is a Rust class | Cooked as normal assets | Inside the pak |

- wasm, shape files, and `wasmtime.dll` are not included in the package (wasmtime is used only in the editor).
- Whether the Rust side is included can be checked in the Development log with `LogMolt: wasm2c: running the compiled-in wasm`. If it does not appear, check whether the plugin is in `<project>/Plugins`. (It is not included when the plugin folder itself is pointed to with `AdditionalPluginDirectories`. See [Installation](#installation).)
- This mechanism works in the project target build. That is why a C++ project is required.
- For license notices, see "License" in [Readme.txt](../Readme.txt).


## Appendix: Find by task

The explanations are in each section. This is only the way to them

### Running without looking at the screen (scripts, AI)

| Task | Section |
|---|---|
| Read the build result from a file (`LastReload.json`) | [Driving it from scripts or AI](#driving-it-from-scripts-or-ai) |
| Write the list of classes and BPs to a file (`molt.Dump`) | [Driving it from scripts or AI](#driving-it-from-scripts-or-ai) |
| Write the current props values to a file (`molt.Props`) | [Driving it from scripts or AI](#driving-it-from-scripts-or-ai) |
| Run the rewritten Rust against the original Blueprint and compare (`molt.BpCompare`) | [Rewriting a Blueprint in Rust](#rewriting-a-blueprint-in-rust) |
| Turn a Blueprint into Rust (`molt.BpToRust`) | [Rewriting a Blueprint in Rust](#rewriting-a-blueprint-in-rust) |
| Start and end PIE, compile a BP (`molt.Test.*`) | [Driving it from scripts or AI](#driving-it-from-scripts-or-ai) |
| Pause the automatic build during a series of edits (`.molt-hold`) | [Hot reload](#hot-reload) |
| Test logic without UE (`cargo test`, `molt::mock`) | [Writing tests](#writing-tests) |
| Run tests inside the real UE (`UeTest`, `step`, `molt.Test.Run`) | [Running tests inside UE](#running-tests-inside-ue) |
| Check the plugin's promises (`SelfTest.ps1`) | [Appendix: Troubleshooting](#appendix-troubleshooting) |

### Reading values and stopping

| Task | Section |
|---|---|
| Write one line to the log (`log!`, `warn!`, `error!`) | [async, logging and profiling](#async-logging-and-profiling) |
| Keep a value on screen (`watch!`) | [async, logging and profiling](#async-logging-and-profiling) |
| Log only when a value changes (`changed!`) | [async, logging and profiling](#async-logging-and-profiling) |
| Log an expression and its value (`trace!`) | [async, logging and profiling](#async-logging-and-profiling) |
| Stop at a line and read variables (`molt.Break`) | [Breakpoints](#breakpoints) |
| What happens when Rust stops | [Hot reload](#hot-reload) |
| Find the places that call a destroyed object (the LogMolt Warning, `molt.WarnGone`) | [Calls do nothing](#calls-do-nothing) |

### Making it faster

| Task | Section |
|---|---|
| Measure time per function (`molt.Profile`, `scope!`) | [async, logging and profiling](#async-logging-and-profiling) |
| Run thousands of objects from one tick | [Moving many objects](#moving-many-objects) |
| Move heavy calculation to C++ (`MLT_HOST`) | [Calling C++ functions directly](#calling-c-functions-directly) |

### Connecting to UE

| Task | Section |
|---|---|
| Call UE functions and properties | [Calling UE functions](#calling-ue-functions) |
| Add callable types (`molt.GenBindings`) | [Calling UE functions](#calling-ue-functions) |
| Read and write project settings (DeveloperSettings) | [Calling UE functions](#calling-ue-functions) |
| Write console commands and Subsystems | [Subsystems and commands](#subsystems-and-commands) |
| Write functions callable from BP | [Function libraries](#function-libraries) |
| Use a BP or C++ class as the parent | [Inheritance](#inheritance) |
| Implement and call interfaces | [Interfaces](#interfaces) |
| Send values and calls in multiplayer | [Replication and RPC](#replication-and-rpc) |

### Shipping

| Task | Section |
|---|---|
| Package on a machine without Rust | [Packaging steps](#packaging-steps) |
| Leave debug code out of Shipping (`not_shipping!`) | [Editor vs packaged builds](#editor-vs-packaged-builds) |
| Which file is made when | [How the outputs relate](#how-the-outputs-relate) |
| Files that go into the package | [What goes into the package](#what-goes-into-the-package) |
| Features not built yet | [Not supported](#not-supported) |

## Appendix: Troubleshooting

Where to look: `LogMolt` in the Output Log, and the notification at the bottom right. Shipping packages output no logs, so check with Development. To check whether the plugin's rules hold in your environment, run `pwsh Tools/SelfTest.ps1` (run it in the plugin folder).

### Stuck at installation

| What happened | LogMolt line | What to do |
|---|---|---|
| `Molt: Rust classes are not running` stays at the bottom right | `... the wasm target is not installed. Run: rustup target add wasm32-unknown-unknown` | Run the command shown, then press Build Again in the notification. |
| `Molt/game.wasm` is not created | `... cargo could not be started. Install Rust (rustup), ...` | Install Rust and add the target. Add `cargo` to PATH and restart the editor. |
| Same | `cargo: error...` | Rust compile error. The following `cargo:` lines show the original rustc output (location, code excerpt, help). |
| Rust does not run in the editor | `wasmtime.dll could not be loaded: ...` | Check that the DLL is in the plugin's `Source/ThirdParty/wasmtime/lib/Win64`. |
| The `target` folder in the Rust folder has grown large | - | It only holds files the build can make again, so you can delete the whole folder (same as `cargo clean`). The first build after that takes a few minutes. |
| Package build stops | `Molt: error: the bundled wasm2c is missing` | Reinstall the plugin (`Source/ThirdParty/wabt` is required). |
| Same | `Molt: error: there is no wasm to package` | Install Rust, or run `molt.BuildRelease` on a machine with Rust and put `game.release.wasm` under version control. |
| Project does not open (module missing) | | Build it as a C++ project. |
| Error at startup | `the shared wasm could not be loaded (...). The Rust classes were created from ...shape` | Classes were created only from the shape file. The contents do not run. Rebuild the wasm (build at editor startup or `molt.Build`). |
| Same | `the shared wasm could not be loaded and there is no shape file` | Classes could not be created either. Do not save levels or BPs that use Rust classes. |

### Edits have no effect

| What happened | Where to look | What to do |
|---|---|---|
| Nothing happens on save | `auto build is on hold while .molt-hold exists` | Delete `Molt/.molt-hold`. |
| Same | No lines appear | Build On Save in editor preferences. Enabled in Project Settings. Whether the saved file is inside `Molt`. |
| New class does not appear in UE | Adding it to the list alone shows nothing. If you try to create that class with `spawn`, `create_widget`, etc., `... No Rust class with that name is in the wasm` appears. | Add it to the `sample::with_classes!(...)` list. |
| Swap was rejected | `wasm was rejected, the previous one keeps running: ...` | The reason follows. |
| Same | `wasm has a different ABI version (wanted N)` | The plugin's C++ and the `Molt/molt` version do not match. Match them and rebuild. |

### Does not compile

Most mistakes in `uclass!` give a sentence that says how to fix it (`write props { ... } before fns { ... }`, `an RPC (server) cannot return a value`, and so on). Only the ones without such a sentence are listed

| rustc line | Cause |
|---|---|
| `no rules expected props` (after the class line) | The `;` at the end of the class line (`pub Name : Parent;`) is missing |
| `no function or associated item named X found` | A function written in fns is not in the `impl` |
| `this function takes N arguments but M arguments were supplied` | The arguments in fns and in the `impl` function do not match (the impl side starts with `self`) |
| `cannot find type X in this scope` (at the parent) | The parent name is misspelled. For a Rust class, list it before this class in `module!` |
| `mismatched types` (at the initial value) | The initial value of a prop does not match its type |

### Stops while running

| What happened | LogMolt line | What to do |
|---|---|---|
| Rust panicked | `panic: ...` (with location) and `rust stopped and will be restarted next frame` | Fix the place of the panic. |
| Heavy processing or infinite loop | `rust stopped ...` (time limit) | Fix the loop. For heavy initialization, increase Call Time Limit Seconds. Time spent in UE processing called from Rust (such as `load` of large assets) is also counted. |
| async disappeared midway | `N async task(s) were running in the previous wasm and are gone` | Swaps always remove them. Make it start on each trigger. |
| Timer or delegate was lost after a replacement | `timer X on Y was dropped by the reload: ...`, `binding X -> Y was dropped by the reload: ...` | That function was removed from fns. Restore it if needed. |

### Calls do nothing

Calling a removed object or a missing function does not crash. The reason is written as one line to LogMolt (the line for a removed object appears outside Shipping builds). Only items whose fix cannot be read from the line are listed.

| LogMolt line | Cause |
|---|---|
| `function was not found: Class::function`, `the Rust wrapper does not match the function ...` | `ue.rs` does not match the current engine. Re-export with `molt.GenBindings`. |
| `object was not found: path` | The `load` path is wrong. Write the location and name as seen in the Content Browser, in the form `/Game/Folder/Name`. For things inside a plugin, use `/PluginName/Folder/Name`. |
| `set_timer failed (... or it takes arguments)` | The function is not in fns, or it takes arguments or returns a value. Only functions of the form `name();` can be used for timers. |
| `add_component failed (... or the class is abstract)`, `new_widget failed ...` | A type that cannot be placed as is (an abstract UE class) was passed. Use a child type that can be placed. `new_widget` also appears when a widget of a different type with the same name already exists. |
| `Class::function did nothing (called from Type::function): the object Name was destroyed ...` | The object behind a handle you kept was destroyed or re-created. Find the object again, or check `is_valid()` before the call. |

The Warning for a call on a destroyed object (the last row above)

- It appears when a UE function, `location()`, `set_location()`, a prop, or a dedicated entry point is called on a destroyed object. The line names the Rust function that made the call and what it called.
- It does not appear in Shipping builds, and its code is not compiled in. Outside Shipping, the only additions are the branch taken when a call cannot be made, and remembering one name on entry to each Rust function.
- If the object was destroyed but not yet collected, the line says `the object Name was destroyed`. If it was already collected, or the number never was an object, it says `the object no longer exists`.
- The same pair (calling Rust function, callee) is logged at most once per 10 seconds. The number of calls not logged in between is added to the next line.
- It does not appear for "nothing" (`Object::NULL`), for `is_valid()`, `cast`, `cast_ue`, or for the batch `locations` and `set_locations`.
- A destroyed object passed as an argument of a UE function is passed as "nothing" and the function is called. No Warning appears then either (a dedicated entry point is not called when an argument is a destroyed object, and the Warning appears).
- If you call destroyed objects on purpose and tell them apart by the returned false / None, turn it off with `molt.WarnGone 0` in the console.

### Distorted shapes and missing colour

Things that happened when building a scene by adding components from Rust.

| What you see | Cause | Fix |
|---|---|---|
| Instances of an InstancedStaticMesh layer are flattened or stretched into needles | The first component added to an actor becomes its root. If a widely scaled floor or water plane is added first, its scale applies to every component added afterwards | Put the scaled object on its own actor, or add a SceneComponent with scale 1 first so that it is the root |
| Instances of a layer are black or invisible | The engine material `/Engine/EngineMaterials/EmissiveMeshMaterial` does not show its colour on instanced layers (it does on an ordinary StaticMeshComponent) | Use `/Engine/BasicShapes/BasicShapeMaterial` on layers and add brightness with lights |
| Long ghost lines trail behind moving instances | `batch_update_instances_transforms` is called with teleport set to true | Pass false for teleport on layers that move every frame |
| An engine warning about multiple DirectionalLights is drawn on screen | Two DirectionalLights were placed | Use one. If two are needed, call `set_forward_shading_priority(1)` on the main one |
| cargo succeeds, but loading fails and the class is missing | UE does not distinguish upper and lower case in names. Two props, such as `hp_max` and `hpMax`, become the same name in UE | Rename one of them. LogMolt gives the reason |

### UMG issues

| What happened | What to do |
|---|---|
| WBP fails to compile, a WBP-path Error appears in LogMolt, and nothing happens when parts are touched | Place parts in the WBP with the names and types written in Rust `widgets`. Make parts that are not required `Option<T>`. |
| WBP does not appear in the packaged build | Put the WBP loaded by string path into Directories to Always Cook. |
| Keys do not work | Click the game screen once (UE behavior). |
| Drag does not start, or nothing happens on release | Check the names and shapes of the fns (see [Writing drag and drop](#writing-drag-and-drop)). No error appears. |
| An event comes twice | Check whether the same processing is bound from another function too. |
