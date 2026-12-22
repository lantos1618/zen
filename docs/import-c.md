# Import C functions into a Zen package

Use the self-hosted Zen compiler with Clang and a C11 toolchain. This example calls the SQLite library installed on the host. Run it in a new directory with `zen` on your path.

```sh
mkdir src
zen import-c sqlite3.h sqlite3_libversion_number sqlite3_threadsafe -o src/sqlite_api.z
```

The [import driver](../src/compiler/import_driver.z) writes a [Zen implementation and its public interface](../src/compiler/import_c.z). It checks both files with Zen and verifies the generated C signatures against the installed header with Clang. It refuses to overwrite either file.

```zen
// src/sqlite_api.zh (generated)
sqlite3_libversion_number*: () i32
sqlite3_threadsafe*: () i32
```

```zen
// src/main.z
{sqlite3_libversion_number, sqlite3_threadsafe} = @pkg.local.sqlite_api

main* = () u8 {
    0 < sqlite3_libversion_number() && !(sqlite3_threadsafe() < 0) ? 0
    1
}
```

```zen
// build.z
demo = Executable(source: "src/main.z", local: "src")
```

Link SQLite and run the program. It exits with status zero on success.

```sh
out=$(zen build build.z -- -- -lsqlite3)
"$out/targets/demo/demo"
```

## Finding installed libraries

If SQLite supplies a `sqlite3.pc` file, declare it on the target in `build.z`. Zen discovers compiler and linker flags for each target, including requirements inherited from static libraries.

~~~zen
demo = Executable(source: "src/main.z", local: "src", libraries: ["sqlite3"])
~~~

Generate the binding using the same package name, then build with `zen build .`. Alternatively, keep the original manifest and supply the package on both commands as shown below.

```sh
zen import-c sqlite3.h sqlite3_libversion_number sqlite3_threadsafe -o src/sqlite_api.z --pkg=sqlite3
out=$(zen build build.z --pkg=sqlite3)
```

For a custom installation, pass include flags after the first `--` and link flags after the second.

```sh
zen import-c sqlite3.h sqlite3_libversion_number sqlite3_threadsafe -o src/sqlite_api.z -- -I/opt/sqlite/include
out=$(zen build build.z -- -I/opt/sqlite/include -- -L/opt/sqlite/lib -lsqlite3)
```

`CLANG` and `PKG_CONFIG` can point to alternate executables. The [shared host driver](../src/host/zen_host_tools.z) passes arguments directly to each tool.

## SDL2 beside the project

For a prebuilt SDL2 SDK, declare [`NativeLibrary`](build-design.md#native-libraries) in `build.z` and import functions from `@pkg.local.sdl`. The [runnable example](../dev/examples/sdl2/README.md) generates its own bindings during `zen build .` using Clang. It works without pkg-config on macOS and Linux.

## System SDL2 on Linux

With SDL2 development files installed, run this in an empty project directory. The importer uses Clang's underlying unsigned integer spelling for SDL's `Uint32` parameter.

~~~sh
mkdir src
zen import-c SDL.h SDL_Init SDL_GetTicks SDL_Quit -o src/sdl_init.z --pkg=sdl2
~~~

~~~zen
// build.z
sdl_init = StaticLibrary(source: "src/sdl_init.z", header: "src/sdl_init.zh", libraries: ["sdl2"])
client = Executable(source: "src/main.z", dependencies: [sdl_init])
~~~

~~~zen
// src/main.z
{SDL_Init, SDL_GetTicks, SDL_Quit} = @pkg.local.sdl_init
main* = () u8 {
    SDL_Init(0) != 0 ? 1
    first = SDL_GetTicks();
    second = SDL_GetTicks();
    SDL_Quit();
    second < first ? 2
    0
}
~~~

~~~sh
out=$(zen build .)
"$out/targets/client/client"
~~~

This checks initialization, the millisecond timer and shutdown without opening a window. The executable inherits the SDL2 link flags from `sdl_init`.

## Supported prototypes

The self-hosted importer reads explicit C prototypes from Clang on LP64 hosts.
A no-argument function must declare `(void)`. Selecting a function also generates
the types it uses. You can request a type by name or import the generated
helpers from a `NativeLibrary` target.

| C declaration | Generated Zen | Call behavior |
| --- | --- | --- |
| Fixed-width or standard integer, `size_t`, `ptrdiff_t`, boolean, float, double | Matching scalar | Passed by value |
| `void` result | `void` | No return value |
| `const char *` argument | `Slice<u8>` | Temporary NUL-terminated copy, freed after the call |
| `int *` argument | `MutPtr<C_i32>` | Borrow the cell's `value` field |
| `Point` or `struct Point` | `Point` | Pass or return a record by value, including nested records |
| `const Point *` argument | `Ptr<Point>` | Read-only borrow |
| `Point *` argument | `MutPtr<Point>` | Copy changed fields back to the caller |
| `Handle *` with an incomplete struct | `Handle` | Opaque handle with an `address` field, zero for null |
| `Handle **` with an incomplete struct | `MutPtr<Handle>` | C can set, replace or clear the handle |
| `Point **` with a complete struct | `MutPtr<C_Ptr_Point>` | Borrow a slot holding a pointer to a record |
| `int **`, `void **` | `MutPtr<C_Ptr_i32>`, `MutPtr<C_Ptr_void>` | Borrow a pointer slot |
| `const char **` | `MutPtr<C_ConstPtr_char>` | C can replace the pointer to read-only bytes |
| `int *const *` | `Ptr<C_Ptr_i32>` | C can read the pointer but cannot replace it |
| `union Event` | `Event` | Pass or return all the union's bytes |
| `SDL_Event *` | `MutPtr<SDL_Event>` | Copy the full event back after the call |
| `double payload[8]` in `Event` | `Event_payload_Array` | Fixed scalar array with fields `part0` through `part7` |
| `int (*fn)(int, int)` | `C_callback_i32_i32_i32` | Pass a [typed function handle](#passing-a-zen-function-to-c) |

Use the C backend for these typed bindings. It checks generated prototypes
against the header and verifies record sizes, alignment and field offsets.

### Structs, unions and arrays

Nested structs retain their fields. For example, the [SDL2 demo](../dev/examples/sdl2/game/src/main.z)
reads a key code through `SDL_Event_key(event).keysym.sym`. A named field
with an anonymous struct type, such as `struct { int x, y; } pair;` inside
`Event`, gets the generated type `Event_pair_Record`. A pointer field holds
its address as a `usize`. Copying the record leaves the pointed-to data in place.

For a union `U`, Zen uses Clang's size and alignment to preserve the entire
object. Supported alignments are 1, 2, 4 and 8 bytes. Use the generated
helpers to work with its members.

| Helper | Effect |
| --- | --- |
| `U_zero()` | Create zeroed storage for a call that fills a union |
| `U_from_<field>(value)` | Create a union with the named member set |
| `U_<field>(value)` | Copy out the named member with its declared type |

The helpers do not track which member is active. Check the library's event
tag or other discriminator before reading a payload. For example, SDL's
`SDL_Event_type(event)` identifies when to call `SDL_Event_key(event)`.

The [import test](../tests/compiler/check-import-c.sh) constructs a nested
member and reads it back.

```zen
pair = Event_pair_Record(x: 22, y: 20);
event = Event_from_pair(pair);
result = Event_pair(event);
```

When the active member is `double payload[8]`, use
`Event_payload(event).part7` to read its last element.

### Pointer slots and lifetimes

For a pointer output, initialize a mutable handle with `address: 0` and
pass it directly. The [double-pointer test](../tests/compiler/check-import-out.sh)
covers null, replacement and read-only slots. The SDL2 example uses two such
outputs in one call.

```zen
window ::= SDL_Window(address: 0);
renderer ::= SDL_Renderer(address: 0);
created = SDL_CreateWindowAndRenderer(1152, 648, SDL.resizable, window, renderer);
```

Check the return code and the resulting addresses. The slot is borrowed
only for the call. Follow the library's lifetime and release rules for any
pointer it returns. A `const char *` input uses a temporary copy that ends
at the first zero byte. A `const char **` output holds a C pointer with the
library's own lifetime.

Use a C adapter with a supported fixed signature for functions that retain
borrowed storage, variadic functions, triple pointers, double-pointer results
or flexible array members.

Run `make check-import-c` with Clang available to exercise standalone imports,
package builds, records, unions, pointer slots, callbacks and error cases.

## Passing a Zen function to C

Suppose `callback.h` declares a binary operation and a function that calls it.

```c
typedef int (*Transform)(int, int);
int apply(Transform fn, int x, int y);
```

Import `apply` and `Transform` from the generated module. A `.Callback` binding
names a local Zen function in the second argument of `c.symbol`. The factory
returns a typed handle without allocating memory.

```zen
{Transform, apply} = @pkg.local.api

add = (x: i32, y: i32) i32 { x + y }
transform: () Transform = ffi(.Callback, c.symbol("callback.h", "add"))

answer* = () i32 { apply(transform(), 17, 25) }
```

Zen checks that the target exists. The C compiler checks its signature
against the header before taking the address. Inline parameters such as
`int (*fn)(int, int)` produce the type `C_callback_i32_i32_i32`, with the
result listed first. A callback returned by C can also be passed back to C.

Use top-level functions with fixed scalar parameters and a scalar or void
result. Capturing closures and variadic callbacks are unsupported.
