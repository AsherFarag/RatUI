# <img src="Logo_SVG.svg" alt="RatUI Logo" style="width: 75px"> RatUI 

RatUI is a Retained-Mode Graphical User Interface library built for C++20.
It's designed for games and aims to integrate into your codebase rather than the other way around.

**[▶ Try Me](https://asherfarag.github.io/RatUI/)** — the examples running live in your browser (WebGL2).

> **Early days:** RatUI is pre-1.0. Expect breaking API changes between minor versions (0.1 → 0.2); see the [CHANGELOG](CHANGELOG.md).

---
![RatUI_Sandbox_LeObF4pG9w](https://github.com/user-attachments/assets/c17694b1-c2f8-42b1-94c2-398375ee9c72)
---
<img width="3840" height="1801" alt="image" src="https://github.com/user-attachments/assets/343a12e9-2f6d-47dd-bfca-7d51c0a73c91" />

## Features

* **Retained-mode widgets:** panels, buttons, text, text input, sliders and scroll containers, with a `Scene` that owns them and handles input, layout and drawing.
* **Layout engine:** horizontal, vertical, overlay and grid layouts, with content, fixed, percent and flex sizing, padding, margins, spacing, size constraints, anchored positioning and safe areas (notches, TV overscan).
* **Text:** MTSDF glyphs that stay sharp at any size, HarfBuzz shaping, word wrapping (including CJK line breaking rules), clip/ellipsis/fade overflow, outlines, drop shadows and per-glyph reveal for dialogue.
* **Theming:** colors, brushes, corner radii, fonts and text styles are looked up by key, so swapping a theme restyles the whole scene live.
* **Input and navigation:** mouse, touch, pen, keyboard and gamepad input; directional and Tab navigation, navigation groups and modal scopes for controller-driven menus.
* **Game friendly:** `Scene::DispatchInputEvent` and `Scene::IsPointerOverUI` tell your game which input is the UI's and which is its own.
* **Animation:** easing curves and interpolation for animating widget properties.
* **Backend-agnostic core:** the core has no third party dependencies. FreeType/HarfBuzz text and an OpenGL 3.3 / WebGL2 renderer are opt-in backends, and you can plug in your own through `IRenderer` and `ITextMetrics`.
* **Callbacks and Signals:** single-target `Callback`s with return values, and multicast `Signal`s with connections and collectors.
* **Bring your own types:** math, container and callback types (`String`, `Array`, `Callback`, ...) are user overridable and default to the STL.
* **Runs on the web:** the examples build to WebAssembly with Emscripten.

## Repository Structure

 ```bash
RatUI
 ├───Examples      # Example apps using RatUI
 ├───Include/RatUI # Public API
 ├───Source/RatUI  # Library sources
 ├───Scripts       # Build and utility scripts
 ├───cmake         # CMake helper modules and the package config template
 └───Tests         # Unit tests, plus a find_package() consumer in Tests/Package
 ```

## Requirements

**For examples and tests:**
- C++20‑compatible compiler (GCC, Clang, MSVC)
- [CMake](https://cmake.org/) 3.16+ (3.21+ to use the bundled `CMakePresets.json`)

## Example

A button with a label, using the OpenGL and FreeType backends. RatUI doesn't create windows or read input
itself: you give it an OpenGL context and translate your platform's events into `InputEvent`s.
[`Examples/Application`](Examples/Application/Application.cpp) is a complete SDL2 host to copy from.

```cpp
#include <RatUI/RatUI.h>
#include <RatUI/Backends/FreeType/TextMetrics.h>
#include <RatUI/Backends/OpenGL/OpenGLRenderer.h>
#include <RatUI/Widget/ButtonWidget.h>
#include <RatUI/Widget/PanelWidget.h>
#include <RatUI/Widget/TextWidget.h>
#include <cstdio>

using namespace RatUI;

// --- Setup (once you have a window and an OpenGL 3.3 context) ---
OpenGL::OpenGLRenderer renderer;
FreeType::FontCache    fontCache;
fontCache.RegisterFontHandle( FontHandle{ 1 }, "Fonts/Roboto-Medium.ttf" );

FreeType::TextMetrics textMetrics{ fontCache };
GlyphAtlas            atlas{ renderer, textMetrics };
DrawList              drawList{ atlas };

// One context is shared by every scene: a HUD, a menu, a panel per world object.
UIContext ui;
ui.TextMetrics  = &textMetrics;
ui.DefaultTheme = Themes::Dark();
ui.NavMap.BindDefaultDesktop();

Scene scene{ ui };

// --- Build the UI ---
PanelWidget* root = scene.CreateRootWidget<PanelWidget>();
root->GetLayout()
    .LayoutType( ELayoutType::Vertical )
    .Padding( Edges::All( 16_u ) )
    .Spacing( 8_u );

ButtonWidget* button = scene.CreateWidget<ButtonWidget>( root->GetLayoutID(), []( ButtonBaseWidget& ) { std::puts( "Clicked!" ); } );
button->GetLayout().FixedWidth( 160_u ).FixedHeight( 40_u ).ChildAlign( EAlign::Center );

TextLayoutStyle labelStyle{};
labelStyle.Font = FontHandle{ 1 };
labelStyle.Size = 16_u;
scene.CreateWidget<TextWidget>( button->GetLayoutID(), Text{ "Click me" }, labelStyle ); // Text lets clicks through to the button.

// --- Every frame ---
// Your platform's input, translated to RatUI InputEvents.
if ( !scene.DispatchInputEvent( event ) )
{
    // The UI didn't use it: it is your game's.
}
scene.Tick( deltaSeconds ); // Before layout, so what it changes is laid out this frame.
scene.UpdateLayout( { Unit{ (f32)width }, Unit{ (f32)height } } );

renderer.SetViewport( width, height );
drawList.Clear();
scene.Render( drawList );
drawList.Flush( renderer );
```

`OpenGLRenderer.h` includes `<GL/glew.h>` by default; define `RATUI_OPENGL_INCLUDE` (e.g. `-DRATUI_OPENGL_INCLUDE=<glad/gl.h>`) to use a different loader.

### Callbacks and Signals

A widget's notifications (`OnClick`, `OnChanged`, `OnSubmit`, `OnScroll`, and an animation's `OnStart` / `OnComplete` / `OnLoop`) are `Signal`s, so any number of targets can listen. A `Callback` holds a single target and can return a value. Both use the signature form and are driven by free functions:

```cpp
// Any number of targets, called in the order they connected.
Connect( button->OnClick, []( ButtonBaseWidget& ) { std::puts( "Clicked!" ); } );
Connection connection = Connect( field->OnSubmit, [&]( const String& a_Text ) { Save( a_Text ); } );
Disconnect( field->OnSubmit, connection ); // Optional: keep the Connection only if you need to disconnect.

// One target, with a return value.
Callback<bool( int )> isValid = []( int a_Value ) { return a_Value > 0; };
bool ok = InvokeOr( isValid, false, 5 ); // Or Invoke (must have a target) / TryInvoke( isValid, result, 5 ).

// Return values from a Signal go through a collector, never "the last one wins".
Signal<bool( const InputEvent& )> onKey;
Collect::UntilTrue handled;
EmitWith( onKey, handled, event );
```

Connecting or disconnecting from inside a target is safe, and a `Connection` is plain data: hand it back to its signal to disconnect, and a stale one is ignored.

#### Using your own Callback or Signal

- **Callback:** add a `RatUICallbackImpl.h` to your include path that defines `RATUI_OVERRIDE_CALLBACK_IMPL`, a `CallbackImpl<Signature>` template and its `CoreTraits` (`Signature`, `ReturnType`, `IsBound`, `Unbind`, `Invoke`). The template's parameter must be the signature (e.g. `inplace_function<Sig, 64>`). Callbacks are called through a const reference, so `std::move_only_function` does not fit.
- **Signal:** add a `RatUISignalImpl.h` that defines `RATUI_OVERRIDE_SIGNAL_IMPL`, `SignalImpl<Signature>` with its `CoreTraits`, and `ConnectionImpl` (whatever handle your `Connect` returns). RatUI's own code only needs `Connect( signal, callback )`, which it only gives bound callbacks, and `Emit( signal, args... )`, which must cope with being called again from inside a target. It never connects, disconnects or destroys a signal mid-emit, and never keeps a `Connection`. `Disconnect`, `IsConnected`, `DisconnectAll`, `Size`, `Empty` and `EmitWith` are only compiled where your code uses them.

See `Core/Callback.h` and `Core/Signal.h` for the defaults.

## Building from Source

Everything is opt-in. A plain configure builds only the header-light core
library and needs no third party dependencies at all:

```bash
git clone https://github.com/AsherFarag/RatUI.git
cd RatUI
cmake -B build -S .
cmake --build build
```

Turn on what you actually need:

```bash
cmake -B build -S . -DRATUI_BUILD_TESTS=ON -DRATUI_BUILD_EXAMPLES=ON
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
```

Or use one of the bundled presets (`lib`, `tests`, `examples`, `dev`, `release`):

```bash
cmake --preset dev
cmake --build --preset dev
ctest --preset dev
```

### Options

| Option | Default | Description |
| --- | --- | --- |
| `RATUI_FETCH_DEPENDENCIES` | `ON` (standalone) | Download and build any dependency `find_package()` cannot locate |
| `RATUI_BACKEND_FREETYPE` | `OFF` | FreeType text backend (FreeType + HarfBuzz + msdfgen) |
| `RATUI_BACKEND_OPENGL` | `OFF` | OpenGL renderer backend (GLEW + OpenGL; implies the FreeType backend) |
| `RATUI_BACKEND_BGFX` | `OFF` | bgfx renderer backend (**experimental**: not built in CI yet) |
| `RATUI_BUILD_TESTS` | `OFF` | Build the Catch2 test suite |
| `RATUI_BUILD_EXAMPLES` | `OFF` | Build the examples app (enables the OpenGL backend if no renderer is selected) |
| `RATUI_ENABLE_ASSERTS` | `ON` | Enable RatUI runtime assertions |
| `RATUI_INSTALL` | `ON` (standalone) | Generate install/export rules |

Enabling a backend defines a matching macro on the `RatUI` target
(`RATUI_BACKEND_FREETYPE=1`, `RATUI_BACKEND_OPENGL=1`, `RATUI_BACKEND_BGFX=1`),
so your code can check which ones are available.

### Dependencies

Every dependency is resolved the same way:

1. Use the target if your project already defines it.
2. Otherwise `find_package()` it (system, vcpkg, Conan, ...).
3. Otherwise, if `RATUI_FETCH_DEPENDENCIES=ON`, download and build it.
4. Otherwise fail with a message explaining what is missing.

The fetched versions are pinned in cache variables (`RATUI_FREETYPE_TAG`,
`RATUI_HARFBUZZ_TAG`, `RATUI_MSDFGEN_TAG`, `RATUI_SDL2_TAG`, `RATUI_CATCH2_TAG`,
`RATUI_BGFX_TAG`, `RATUI_GLEW_URL`) and can be overridden on the command line.

> Install rules are skipped automatically when a dependency was fetched, because
> a fetched dependency cannot be exported. Install the dependencies properly to
> produce an installable RatUI package.

### Web (WebAssembly)

The `web` preset builds the examples app with [Emscripten](https://emscripten.org/docs/getting_started/downloads.html)
(needs emsdk activated and Ninja). CI publishes it to GitHub Pages on every push to `main`.

```bash
cmake --preset web
cmake --build --preset web --target RatUI_Examples
python -m http.server -d build/web/Examples   # open RatUI_Examples.html
```

### Using RatUI in your project

With `FetchContent`:

```cmake
include(FetchContent)
FetchContent_Declare(RatUI
    GIT_REPOSITORY https://github.com/AsherFarag/RatUI.git
    GIT_TAG        v0.2.1)
set(RATUI_BACKEND_OPENGL ON)
set(RATUI_FETCH_DEPENDENCIES ON)
FetchContent_MakeAvailable(RatUI)

target_link_libraries(MyApp PRIVATE RatUI::RatUI)
```

Or against an installed copy:

```cmake
find_package(RatUI REQUIRED)
target_link_libraries(MyApp PRIVATE RatUI::RatUI)
```

## Contributing

Contributions are welcome.

For now:
* Open an issue to discuss changes or ideas
* Keep code consistent with the existing style
* Add and ensure tests (if applicable) pass

More detailed guidelines coming soon.

## License

RatUI is licensed under the **MIT License** - see the [LICENSE](https://github.com/AsherFarag/RatUI/blob/main/LICENSE) file for details.
