# Molt Guide

Version: 0.2.0 (UE 5.9, Win64, Wasmtime 51.0.0, wabt 1.0.38)

[1. What it does](#1-what-it-does) / [2. Getting started](#2-getting-started) / [3. Building UI](#3-building-ui) / [4. How it works](#4-how-it-works) / [5. Building and shipping](#5-building-and-shipping) / [Appendix: Troubleshooting](#appendix-troubleshooting)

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
- No replication or RPC
- Runtime speed does not reach C++. Actors that tick take about 1.7 to 2.5 times as long as C++, and about 0.75 times as long as BP (measured in a Development packaged build). Each UE call adds a fixed cost, so when placing many objects that call UE often in tick, make the frequently called ones use a [dedicated entry point](#calling-c-functions-directly)
- Packaged builds (Development and Shipping) run the wasm embedded in the EXE. Hot swap, stopping on a line, and stopping long calls are not available
- The plugin does not ship wasm. Rust is needed to build the first wasm

### Architecture

![Architecture](figures/architecture.svg)

Arrows point from the side that uses something to the side that is used. The two thick lines are the boundary between UE and Rust. Packaged builds include only MoltVM and MoltCore. The wasm is converted to C and built into MoltVM (wasmtime.dll is not included). MoltEd (save watching, swapping, tools) and MoltBP (nodes that show Rust fns in the BP menu) are editor-only

## 2. Getting started

### Installation

1. Place the plugin in `<Project>/Plugins/Molt` (enabled by default)
2. Build the project (for the editor). For a new project, choose C++ when you create it (Games → Blank, Project Defaults set to C++). For a BP-only project, first add one C++ class
3. Open the editor. A `Molt` folder is created directly under the project, and cargo runs once to create `Molt/game.wasm`. The first cargo run takes 1 to 2 minutes, because the UE function wrapper `ue.rs` is large. From the second run on, it takes about 1 second

You can also place the plugin in another folder and write that folder itself (`.../Molt`) in `AdditionalPluginDirectories` in the `.uproject`. The editor will run this way, since it loads the DLL built by the other project. However, the UE build only searches for plugins in child folders of the location written, so in this form it does not find the plugin. Packaging finishes without an error, but the plugin does not end up in the game EXE (checked with Shipping). For games you ship, use the placement in step 1

If `LogMolt: loaded at startup` appears in the Output Log, the plugin is loaded. On the first run of a new project, the warning `there is no shared wasm yet` appears before cargo finishes. This is the normal flow. If it does not appear, see [Stuck at installation](#stuck-at-installation)

The `Molt` folder holds all the Rust for this project. The inside of the plugin is not rewritten

| Item | What it is | Version control |
|---|---|---|
| `Cargo.toml` | Workspace definition. Copied once at first, then it is yours. You may add crates (not overwritten when the plugin is upgraded) | Check in |
| `game` | Your game crate. Write classes here. This becomes the wasm | Check in |
| `sample`・`molt` | Sample crates and the Rust-side entry point (includes `ue.rs`, the UE function wrapper) | Check in. Overwritten when the plugin is upgraded, so do not edit |
| `game.wasm`・`game.shape` | The wasm used by everyone, and the shape reference file ([Shape files](#shape-files)) | Check in |
| `game.release.wasm` | Wasm for shipping (optimized; see [Packaging steps](#packaging-steps)) | Check in |
| `target` | cargo output | Do not check in |

The sample source is in `Molt/sample/src`. It is included in `game` and built into the same wasm. The levels and WBPs are in the plugin's Content (turn on "Show Plugin Content" in the Content Browser settings to see them)

| Sample | Source | GameMode | Level | WBP |
|---|---|---|---|---|
| Conveyor (the smallest class) | `lib.rs` | | | |
| Shape Rush (one full game) | `arena.rs` | `ArenaMode` | `/Molt/ShapeRush/L_ShapeRush` | `/Molt/ShapeRush/WBP_ScoreBoard` |
| UI Playground (UMG events) | `playground.rs` | `PlaygroundMode` | `/Molt/UIPlayground/L_UIPlayground` | `/Molt/UIPlayground/WBP_Playground` |
| Class Gallery (one class at a time, for each class that can be a parent) | `gallery.rs`・`blueprint_parent.rs` | `BP_GalleryMode` (BP with `GalleryMode` as its parent) | `/Molt/ClassGallery/L_ClassGallery` | |

- Shape Rush and UI Playground work even if nothing is placed in the level. Switching is done by GameMode only. Class Gallery runs with the bundled level. Its GameMode is a BP, and it selects the player controller, pawn, and HUD using the BP defaults
- Samples work while `game` includes them (`sample::with_classes!` in `game/src/lib.rs`). After you remove them, only the class shells remain and they do not run. The assets are not broken

The `UnrealEditor.exe` in the commands below is in the engine's `Engine\Binaries\Win64` folder. `<.uproject>` is the full path of the project file. Close the editor before running the commands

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
- Handles are not raw pointers. Calling with the handle of a destroyed object does not crash. It returns false / None / 0, and the reason appears in LogMolt. If received as `Option<T>`, a destroyed object becomes None.
- To reinterpret a type, check it first: `obj.cast::<T>()` goes to a `uclass!` type, and `obj.cast_ue::<T>()` goes to a UE class. To pass "nothing", use `Object::NULL`.

Mapping to UE types (the same for props, fn arguments and return values, and wrappers of UE functions)

| Rust | UE |
|---|---|
| `bool` | bool |
| `i32` | int32, uint8, int8, int16, uint16, enum (passed as a number) |
| `i64` | int64, uint32, uint64 |
| `f32` / `f64` | float / double |
| `String` | FString, FName, FText (decided by the other side's type. Rust props are FString) |
| `Vec3` / `Rot` / `Color` | FVector / FRotator (degrees) / FLinearColor |
| `Actor` and other handles, `Option<handle>` | UObject pointer, weak reference |
| Structs in `ue.rs` (`HitResult`, `Vector2D`, etc.) | USTRUCT (types that cannot be passed, editor-only types, and removed fields are not included) |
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
- Initial values can also be structs, arrays, and maps. Handle props cannot have one and always start as none (None).
- While a handle is stored in a prop, the object it points to is not removed by GC.
- A prop with the same name as a parent class prop is not created, and LogMolt shows `hides a property of the parent class`.
- fns are written as `name(arg: type, ...) -> return type;`. There is one return value. Arguments returned by reference and enum arguments cannot be written. Arguments total up to 32 slots (`Vec3` and `Rot` take 3, `Color` takes 4, others take 1).

fns written with the names and shapes below are called from UE events. Others become functions that UE can call (BP nodes, timers, delegates). They appear in the BP right-click menu and are added or removed as soon as you save. A fn with the same name as a function of the UE parent class is called from that parent function's entry.

| Parent | fns called from UE |
|---|---|
| Children of Actor or ActorComponent (Pawn, Character, GameModeBase, StaticMeshActor, ...) | `begin_play()`, `tick(dt: f32)`, `end_play()` |
| Children of `Hud` | The three above and `draw_hud()`. Drawing to the canvas (`draw_text` etc.) works only inside `draw_hud` |
| `UserWidget` | `build_widget()`, `construct()`, `tick(dt: f32)`, and the three drag and drop functions |
| `GameInstanceSubsystem`, `WorldSubsystem`, `LocalPlayerSubsystem`, `EngineSubsystem` | `initialize()`, `deinitialize()`. GameInstance and World ones also `tick(dt: f32)`, World ones also `world_begin_play()` ([Subsystems and commands](#subsystems-and-commands)) |

- If the name or shape differs from the table, it becomes a plain function and is not called by events (no error is shown).
- `begin_play` and the others are received by overriding the parent's BP events (ReceiveBeginPlay, ...). BP events not in the table can also be received by a fn named in snake case after the UE name (`receive_actor_begin_overlap(other: Option<Actor>)`). Add a `BlueprintImplementableEvent` to your own C++ class and Rust can receive it too.
- Only a class that has `tick` ticks.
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
- When a BP with a Rust class as parent writes its own BeginPlay or other event, the Rust function does not run unless the BP calls the parent with a Parent node, just like a BP child of a BP. UE places the Parent node in a newly created BP. Without it, compiling the BP shows a warning.
- To also run the parent's part, call the parent function from the child function. If you do not, the parent's part does not run. For a Rust parent, write `Brute::begin_play(self.0)`. For a BP parent, use the `blueprint_parent!` type: `EnemyBase::begin_play(self.0)` (`begin_play`, `tick`, `end_play`, `draw_hud`). A Rust parent is written before the child in the class list.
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
- Call functions and custom events that the BP itself has made with `bp_fn!`. Pass the arguments as values in the order of the BP's inputs, and write the return type after `->`. The return value is the BP's output (a tuple in output order if there are several).

```rust
let score = bp_fn!(self, "/Game/Enemies/BP_EnemyBase", "AddScore", (5, "boss".to_string()) -> i32); // Option<i32>
bp_fn!(self, "/Game/Enemies/BP_EnemyBase", "Flash", ());                                            // bool: whether it was called
```

  - If the object is gone, the function does not exist, or the number of arguments does not match, it is not called and you get `None` or `false`. LogMolt shows the reason.
  - Only the number of arguments and return values is checked. If the types differ but the counts match, the call goes through and the values are garbled. Match the BP function's types.
  - Pass strings as `String`.

### Calling UE functions

You can call UE functions exposed to BP as Rust functions (`Molt/molt/src/ue.rs`. Do not edit by hand).

```rust
let (found, hit) = KismetSystemLibrary::line_trace_single(*self, start, end, 0, false, &ignore, 0, false, Color::WHITE, Color::WHITE, 0.0);
ue_prop!(player, "/Script/Engine.PlayerController", "bShowMouseCursor", bool).set(true);
```

- Names are snake_case. A leading `K2_` is dropped. Strings are `&str`, arrays are `&[T]`, structs are `&T`, and enums are passed as `i32`.
- Arguments returned by reference are included in the return value (the return value, then the reference-returned arguments, in order). A function with no return value returns a bool for whether it could be called.
- For settings that can only be reached through a property, with no function, use `ue_prop!`. The class path can differ per call, such as a path received as an argument.
- A C++ function that BP can override (BlueprintNativeEvent) runs the BP or Rust override of the object it is called on (the same as when UE calls it from C++).
- Functions that take soft references, interfaces, or delegates as arguments are not generated. The reason is in `Molt/molt/ue_skipped.txt`.
- Callable classes are those in the Binding Classes project setting. The default `*` covers all classes from the engine, enabled plugins, and game modules that also exist in the packaged build (editor-only classes are excluded).
- After you add a UCLASS to your C++, add a plugin, or upgrade the engine, run `molt.GenBindings` in the console before saving the `.rs`. No C++ build is needed. Only right after `ue.rs` changes does cargo take 1 to 2 minutes, once.
- To narrow the list, remove `*` and list entries in the form `/Script/Engine.KismetMathLibrary`.

Entry points for creating and finding

| Entry point | What it does |
|---|---|
| `spawn::<T>(ctx, position)` / `spawn_class::<T>(ctx, "class path", position)` | Places a `uclass!` class / a UE class |
| `actor.add_component::<T>("name")` | Adds a component. Types that cannot be placed as they are (UE abstract classes such as `PrimitiveComponent`) are not added, and None is returned |
| `create_widget::<T>(ctx)` / `create_widget_of::<T>(ctx, "class path")` | Creates a UserWidget |
| `new_object::<T>(owner)` / `new_object_of::<T>(owner, "class path")` | Creates an instance of a class based on Object. It is destroyed together with its owner |
| `load::<T>("path")` / `exists("path")` | Loads (None and one Error line if missing) / checks existence only, without loading |
| `class_of::<T>()` | The `uclass!` class itself. Pass it to functions that take TSubclassOf |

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

Functions in `ue.rs` go through reflection, so they cost about twice as much as the dedicated entry point (about 70 ns per call in the packaged build, not counting the function body). Call functions that run many times per tick, and C++ functions not exposed to BP, directly through the dedicated entry point. Write the same name and type on the C++ and Rust sides, one line each.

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
- A delegate calls a function in fns whose arguments match the delegate's in order and type. If they do not match, it is not bound, and LogMolt shows `bind failed: delegate -> function: reason`.
- Binding the same pair twice still calls the function only once.
- Delegates with enum or uint8 arguments cannot be bound.
- There is no way to unbind a bound delegate. It unbinds when the other side or the receiver is destroyed. To pause in the meantime, check a flag in props at the top of the receiving function and return. For a button, `set_is_enabled(false)` makes it impossible to press.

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
- Argument types are the same as fns. There is no return value.
- When a swap changes the shape, bindings made in BP and in Rust remain. Bindings for an event removed from events are dropped.
- Write it after `fns` and before `commands`.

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
- There is no event for the moment a key is pressed. Store the previous frame's value in props and compare.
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

- `spawn_task(owner, async ...)`, `delay(seconds).await`, `next_frame().await`. There is no way to cancel. A task whose owner is gone is discarded.
- Hot swap and rebuilding the Rust after it stops drop all tasks. The number dropped is shown as a Warning. `begin_play` is not called again afterward, so for tasks that must not be lost, start them again on each trigger (event or timer).
- The clock is app time. It does not stop when the game is paused.

| Macro | What it does |
|---|---|
| `log!` / `warn!` / `error!` | Writes one line to LogMolt. The location (file:line) is added. |
| `watch!(obj, "name", value)` | Keeps showing it on a fixed line on screen. After you stop calling it, it stays gray for 5 seconds, then disappears. It does not disappear while play is paused. |
| `watch!(expr)` | Same. The name becomes the text of the expression and the location (file:line). |
| `changed!(obj, "name", value)` | Writes to the log only when the value changes. |
| `trace!(expr)` | Writes "expr = value" to the log and returns the value as is. |

Profiling: in the console, `molt.Profile 1` (turn off with `0`). For each function it shows the time spent in Rust and the time spent in UE functions called from Rust. `molt.Profile dump` writes the table to the log and to CSV in `Saved/Profiling/Molt`. With the launch argument `-MltProfile`, the table is written at exit (same in packaged builds. The Shipping CSV goes to `%LOCALAPPDATA%\<project name>\Saved\Profiling\Molt`). To time part of a function, use `molt::scope!("name");` (do not put it in an inner loop that runs tens of thousands of times).

Running `cargo test` in the `Molt` folder tests the game logic without UE. Since it compiles all of molt, the first run right after `ue.rs` changes takes 1 to 2 minutes. Rules that do not touch UE (calculation, judgment, surface data) can be split into a separate crate that does not depend on molt, and run with `cargo test -p name` to skip the wait.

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

### Driving it from scripts or AI

These let you run "edit, wait, read the result" without looking at the editor. Files are written to the project's `Saved/Molt`.

| Entry point | What it does |
|---|---|
| `LastReload.json` | Written on every build and swap. One round is done when `seq` has advanced and `result` changes from `building` to `reloaded`, `build_failed`, `apply_failed`, or `tool_missing`. `diagnostics` holds cargo errors and warnings (`location` is file:line:column), and `reinstanced` holds the classes that were reinstanced. |
| `molt.Dump` | Writes `State.json`: the Rust classes (parent, kind of parent, fns, props, events, options) and the Blueprints that inherit them (compile status). |
| `molt.Test.PIEStart`, `molt.Test.PIEEnd` | Start PIE in a new window, or end it. The log shows `molt.Test: PIE started` / `ended`. |
| `molt.Test.Compile <BP path>` | Recompiles a Blueprint. The log shows `molt.Test: compiled <path> status=<status>`. |
| `molt.Test.Options <placed actor label> <UE name of the prop>` | Builds the list the Details panel shows, the same way, and logs it: `molt.Test: options <name> = a,b,c`. |

### Settings

| Location | Item | Default | Contents |
|---|---|---|---|
| Project Settings | Enabled | On | When off, wasm is not read and Rust classes are not created. If a level is opened while it is off, Rust class instances placed in it are removed from the level. Do not save in that state. |
| | Workspace | `Molt` | Folder containing Cargo.toml. If there is no Cargo.toml there, the plugin template is copied at startup. If you place Cargo.toml yourself first, nothing is copied, and molt and sample do not come either. |
| | Package | `game` | Package to build as wasm. Its name becomes the name of the wasm and the shape file. |
| | Shared Wasm Dir | `Molt` | Folder for the wasm shared by everyone. Changing it means it is not included in the package, so do not change it. |
| | Call Time Limit Seconds | 5 | Seconds before a single Rust call is stopped. 0 means no limit. |
| | Binding Classes | `*` (all classes) | UE classes written to `ue.rs`. Narrowing it makes the first compile, and the compile right after `ue.rs` changes, shorter. |
| Editor preferences (per person) | Build On Save | On | Auto-build on save |
| | Build Delay Seconds | 0.1 | Seconds to wait after saves stop |
| | Build On Startup | On | Build once at startup |

Both are in Plugins > Molt. Even with both builds turned off, it runs with the wasm in `Molt` as is. People who do not have Rust installed use this form (they cannot change the code).

### Not supported

Not built:

- Platforms other than Win64, including consoles. (The package is built without JIT, but it is not a target.)
- Placing it on the engine side (`Engine/Plugins/Marketplace`). Put it in the project's `Plugins`.
- Rust classes whose parent is a child of UserWidget (CommonUI widgets, ...).
- Replication and RPC.
- Map keys of float or struct. Enum arguments in fns, and arguments returned by reference.
- Delegates with enum or uint8 arguments. No way to unbind a bound delegate.
- Creating structs or UENUMs in UE from Rust. props and fns can use the UE structs in `ue.rs`. Write list-choice values with `options_enum!` in [Props chosen from a list](#props-chosen-from-a-list) (UE sees a string). Make UENUMs and structs in C++ when you need them.
- Key, mouse movement, and hover events on UserWidget.
- Rust classes whose parent is a WBP.
- A way to cancel async. Stopping the async clock with the game pause.
- Swapping wasm in packaged builds.
- Avoiding an engine ensure when an Anim Blueprint or Control Rig compiles. If a BP that uses a Rust class with a native parent depends on one of them, that compile logs an ensure once. Nothing else changes.

## 5. Building and shipping

### How the outputs relate

![Source and generated outputs](figures/build-artifacts.svg)

| Output | When it is made | Location | Under version control |
|---|---|---|---|
| `ue.rs`, `ue_skipped.txt` | When `molt.GenBindings` is run. Not run automatically. | `Molt/molt` | Yes |
| cargo output | Saving `.rs` or `Cargo.toml`, editor startup, `molt.Build` | `Molt/target` | No |
| Shared wasm, shape file | When a swap passes | `Molt/game.wasm`, `game.shape` | Yes |
| Shipping wasm | `molt.BuildRelease`, the start of package cook | `Molt/game.release.wasm` | Yes |
| C for the package | Before the C++ build of the package (the uplugin's PreBuildSteps runs `Tools/MakeW2C.py`) | `Intermediate/MoltW2C` | No |
| Plugin DLL | Project build | Plugin's `Binaries` | |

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
| wasm | Reads `game.wasm` at startup; after that, saves swap it. `-game` reads the same file. | The wasm built into the EXE. Does not read wasm files or shape files. |
| Overlong call | Stopped at 5 seconds by default | Not stopped |
| Breakpoints | Available in PIE | Not available |
| Widget name contract check | At WBP compile and at swap | Not done |
| `ue.rs` export and checks | Available | Not available |
| Log | Appears in LogMolt | Development: appears. Shipping: does not appear. |
| Launch argument `?game=` | Works | Development: works. Shipping: does not work. |
| Save location | `Saved/SaveGames` in the project | Development: `Saved` in the staging folder. Shipping: `%LOCALAPPDATA%\<project name>\Saved` |
| Mesh collision | Not available until mesh compile finishes (first few frames) | Available from the start |

When you want to confirm behavior from outside in Shipping, leave a mark such as a save file instead of logs (Shape Rush's `-MltDemo` does this).

### Packaging steps

On top of the usual UE steps, step 1 below is added. Nothing else needs installing (wasm2c is built from the bundled wabt source with MSVC on the first package build, which takes about a minute, and Python uses the one included with UE).

1. If there are WBPs or BPs loaded by string path, put their folders in Directories to Always Cook. To include the samples, add `/Molt/ShapeRush`, `/Molt/UIPlayground`, `/Molt/ClassGallery`.
2. Package the project.

```txt
<Engine>\Engine\Build\BatchFiles\RunUAT.bat BuildCookRun -project=<.uproject> -noP4 -platform=Win64 -clientconfig=Development -build -cook -stage -pak -stagingdirectory=<output folder>
```

What happens during the package build. Lines appear in the package output (UAT log) prefixed by `Molt:` and `wasm2c:`.

- Before the C++ build, the plugin's PreBuildSteps runs `cargo build --release`, and converts the resulting wasm to C with `wasm2c` (`Intermediate/MoltW2C`). The C++ build compiles that into the EXE.
- On machines without Rust, and when cargo fails, the `Molt/game.release.wasm` under version control is converted to C (a Warning appears). If that is missing too, the build stops. `game.release.wasm` is created by `molt.BuildRelease` in the editor console and at the start of cook.
- In a project without a Rust workspace (`Molt/Cargo.toml`), nothing is done.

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
- For license notices, see "License" in the [README](../README.md).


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

### Stops while running

| What happened | LogMolt line | What to do |
|---|---|---|
| Rust panicked | `panic: ...` (with location) and `rust stopped and will be restarted next frame` | Fix the place of the panic. |
| Heavy processing or infinite loop | `rust stopped ...` (time limit) | Fix the loop. For heavy initialization, increase Call Time Limit Seconds. Time spent in UE processing called from Rust (such as `load` of large assets) is also counted. |
| async disappeared midway | `N async task(s) were running in the previous wasm and are gone` | Swaps always remove them. Make it start on each trigger. |
| Timer or delegate was lost after a replacement | `timer X on Y was dropped by the reload: ...`, `binding X -> Y was dropped by the reload: ...` | That function was removed from fns. Restore it if needed. |

### Calls do nothing

Calling a removed object or a missing function does not crash. The reason is written as one line to LogMolt. Only items whose fix cannot be read from the line are listed.

| LogMolt line | Cause |
|---|---|
| `function was not found: Class::function`, `the Rust wrapper does not match the function ...` | `ue.rs` does not match the current engine. Re-export with `molt.GenBindings`. |
| `object was not found: path` | The `load` path is wrong. Write the location and name as seen in the Content Browser, in the form `/Game/Folder/Name`. For things inside a plugin, use `/PluginName/Folder/Name`. |
| `set_timer failed (... or it takes arguments)` | The function is not in fns, or it takes arguments or returns a value. Only functions of the form `name();` can be used for timers. |
| `add_component failed (... or the class is abstract)`, `new_widget failed ...` | A type that cannot be placed as is (an abstract UE class) was passed. Use a child type that can be placed. `new_widget` also appears when a widget of a different type with the same name already exists. |

### UMG issues

| What happened | What to do |
|---|---|
| WBP fails to compile, a WBP-path Error appears in LogMolt, and nothing happens when parts are touched | Place parts in the WBP with the names and types written in Rust `widgets`. Make parts that are not required `Option<T>`. |
| WBP does not appear in the packaged build | Put the WBP loaded by string path into Directories to Always Cook. |
| Keys do not work | Click the game screen once (UE behavior). |
| Drag does not start, or nothing happens on release | Check the names and shapes of the fns (see [Writing drag and drop](#writing-drag-and-drop)). No error appears. |
| An event comes twice | Check whether the same processing is bound from another function too. |
