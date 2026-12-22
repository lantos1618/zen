# Afterglow

[Afterglow](game/src/main.z) draws a 384 × 216 pixel landscape in a resizable
SDL2 window. The water, birds and fireflies animate at dusk and after dark.

| Control | Action |
| --- | --- |
| Move the mouse over the scene | Guide a cluster of fireflies |
| Left-click the scene or press **N** | Switch between dusk and night |
| **Space** | Pause or resume the animation |
| **Esc** or close the window | Quit and release SDL resources |

Holding a key does not repeat its action. Mouse input outside the scene,
including the bars that appear on resize, is ignored.

## Build and run

Use the self-hosted Zen compiler, Clang and a C11 toolchain. Place a built SDL2
SDK for the host beside the game. The [manifest](game/build.z) expects this layout.

```text
sdl2/
├── SDL2/
│   ├── include/SDL.h
│   └── lib/libSDL2.dylib    # Linux uses libSDL2.so
└── game/
    ├── build.z
    └── src/main.z
```

Run from this directory with the self-hosted `zen` on your path.

```sh
cd game
out=$(zen build .) && "$out/targets/game/game"
```

If your headers are under `include/SDL2`, set `include_dirs: ["include/SDL2"]`
in `build.z`. Keep any versioned shared libraries and symlinks together.
For macOS the tested SDL2 library uses the install name `@rpath/libSDL2.dylib`.
Rebuild after moving the SDK so the executable has the new runtime search path.

## How input reaches Zen

The program imports SDL2 through `@pkg.local.sdl`. The window and renderer
are different handle types. `SDL_CreateWindowAndRenderer` fills both through
C double pointers, represented in Zen as `MutPtr<SDL_Window>` and
`MutPtr<SDL_Renderer>`. The renderer borrows each `SDL_Rect` read-only.

`SDL_PollEvent` writes the full C union into a mutable Zen value. The event
loop reuses the same storage for every poll.

```zen
event ::= SDL_Event_zero();
while(SDL_PollEvent(event) != 0, {
    !controls.handle(event) ? 0
});
```

`Controls.handle` checks `SDL_Event_type(event)` before reading a member.
`SDL_Event_key(event)` gives the keyboard record, including `repeat` and
the nested `keysym.sym` key code. `SDL_Event_motion(event)` supplies the
pointer position. `SDL_Event_button(event)` supplies the button and click
coordinates. SDL maps these positions to the scene's logical pixels.

Zen reads the selected function declarations from `SDL.h`. Inspect the generated
interface with `cat "$out/targets/sdl/sdl.zh"`. The example needs no separate
`zen import-c` step, compiler flags or pkg-config metadata. See
[Native libraries](../../../docs/build-design.md#native-libraries) for the lookup rules
and [supported C signatures](../../../docs/import-c.md#supported-prototypes) for limitations.
