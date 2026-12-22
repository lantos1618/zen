#!/bin/sh
set -eu

zen=${1:?pass the Zen compiler}
root=$(CDPATH= cd "$(dirname "$0")/../.." && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/zen-import-c.XXXXXX")
trap 'rm -rf -- "$work"' EXIT
cc=${CC:-cc}
ar=${AR:-ar}

# Compile the real Linux provider against an imported close on every host.
mkdir "$work/headers"
grep '^HashSize\*' "$root/src/compiler/sha256.zh" > "$work/headers/sha256.zh"
"$zen" import-c unistd.h close -o "$work/headers/posix.z"
grep -Fxq 'close*: (arg0: i32) i32' "$work/headers/posix.zh"
"$zen" --emit=c --interfaces "$work/headers" "$root/src/compiler/sha256_linux.z" > "$work/provider.c"
grep -Fq 'zen_close(' "$work/provider.c"
"$cc" -std=c11 -I"$root/src/host" -fsyntax-only "$work/provider.c"

# Exercise quoted paths in both flag groups, including package discovery.
mkdir "$work/src" "$work/include dir" "$work/lib dir"
cat > "$work/include dir/fixture.h" <<'EOF'
#include <stdint.h>
#include <stdbool.h>
int32_t add_numbers(int32_t, int32_t);
double scale(double, float);
typedef unsigned int FixtureUint;
typedef FixtureUint FixtureTick;
FixtureTick ticks(void);
typedef struct Point { int x, y; } Point;
Point flipped(Point);
typedef struct { Point origin; int scale; } Transform;
typedef union Event { uint32_t kind; double payload[8]; Transform motion; struct { int x, y; } pair; } Event;
typedef union { double real; uint64_t bits; } Number;
typedef struct { Number value; Event event; } Envelope;
Event change(Event);
void update(Envelope *);
Number number(double);
int poll_event(Event *);
typedef struct { int x, y; } Dimensions;
void translate(Point *, const Point *);
typedef struct Handle Handle;
Handle *open_handle(const char *);
int read_handle(Handle *);
typedef struct Unsupported { long double x; } Unsupported;
int unsupported_record(Unsupported);
int callback(int (*)(int, ...));
typedef int **PtrAlias;
PtrAlias unsupported_result(void);
typedef unsigned short FixtureOffset;
void set_offset(FixtureOffset);
bool ready(void);
int unsupported(void *);
int variable(int, ...);
EOF
cat > "$work/fixture.c" <<'EOF'
#include "fixture.h"
#include <string.h>
struct Handle { int value; };
Handle *open_handle(const char *name) {
    static Handle handle = {42};
    return strcmp(name, "zen") == 0 ? &handle : NULL;
}
int read_handle(Handle *h) { return h->value; }
Point flipped(Point p) { return (Point){p.y, p.x}; }
Number number(double x) { return (Number){.real = x}; }
Event change(Event event) {
    event.motion.origin.y += event.motion.scale;
    return event;
}
void update(Envelope *envelope) {
    envelope->value.real *= 2;
    envelope->event.payload[7] = 42.5;
}
int poll_event(Event *event) {
    memset(event, 0, sizeof *event);
    event->kind = 0x100;
    event->payload[7] = 19.25;
    return 1;
}
void translate(Point *p, const Point *by) { p->x += by->x; p->y += by->y; }
static unsigned short offset;
FixtureTick ticks(void) { return 7; }
void set_offset(unsigned short n) { offset = n; }
int32_t add_numbers(int32_t a, int32_t b) { return a + b + offset; }
double scale(double a, float b) { return a * b; }
bool ready(void) { return offset != 0; }
EOF
"$cc" -std=c11 "-I$work/include dir" -c "$work/fixture.c" -o "$work/fixture.o"
"$ar" rcs "$work/lib dir/libfixture.a" "$work/fixture.o"
cat > "$work/src/main.z" <<'EOF'
{add_numbers, scale, set_offset, ready, ticks, Point, flipped, translate, Handle, open_handle, read_handle, Event, poll_event,
 Event_zero, Event_pair_Record, Event_pair, Event_from_pair, Event_kind, Event_from_kind, Event_motion, Event_from_motion, Transform,
 Event_payload, Event_from_payload, Event_payload_Array, change, Envelope, Number,
 Number_real, Number_bits, Number_from_real, number, update} = @pkg.local.math_api
main* = () u8 {
    point = Point(x: 17, y: 25);
    moved ::= flipped(point);
    (moved.x != 25 || moved.y != 17) ? 2
    translate(moved, point);
    (moved.x != 42 || moved.y != 42 || point.x != 17) ? 3
    handle = open_handle("zen");
    (handle.address == 0 || read_handle(handle) != 42) ? 4
    open_handle("").address != 0 ? 5
    event ::= Event_zero();
    (poll_event(event) != 1 || Event_kind(event) != 0x100) ? 6
    Event_payload(event).part7 != 19.25 ? 7
    Event_kind(Event_from_kind(23)) != 23 ? 8
    motion = Transform(origin: point, scale: 17);
    changed = Event_motion(change(Event_from_motion(motion)));
    (changed.origin.x != 17 || changed.origin.y != 42 || changed.scale != 17) ? 9
    envelope ::= Envelope(value: Number_from_real(1.5), event: Event_from_payload(Event_payload(event)));
    update(envelope);
    (Number_real(envelope.value) != 3.0 || Event_payload(envelope.event).part7 != 42.5) ? 10
    Number_bits(number(1.0)) != 0x3ff0000000000000 ? 11
    inline_pair = Event_pair_Record(x: 22, y: 20);
    pair = Event_pair(Event_from_pair(inline_pair));
    pair.x + pair.y != 42 ? 12
    set_offset(5);
    ticks() == 7 && ready() && add_numbers(17, 20) == 42 && scale(1.5, 2.0) == 3.0 ? 0
    1
}
EOF
echo 'client = Executable(source: "src/main.z", local: "src")' > "$work/build.z"
cat > "$work/pkg-config" <<'EOF'
#!/bin/sh
test "$#" = 2 && test "$2" = fixture || exit 1
if test "$1" = "${FIXTURE_BAD_GROUP:-}"; then
    printf '%s' "$FIXTURE_BAD_FLAGS"
    exit 0
fi
case "$1" in
    --cflags) printf '%s\n' "-I'$FIXTURE_ROOT/include dir'";;
    --libs) printf '%s\n' "-L\"$FIXTURE_ROOT/lib dir\" -lfixture";;
    *) exit 1;;
esac
EOF
chmod +x "$work/pkg-config"
export FIXTURE_ROOT="$work"
export PKG_CONFIG="$work/pkg-config"
# Both flag groups must parse before Clang runs, including failures that
# arrive after a complete, valid --cflags result.
reject_flags() {
    if FIXTURE_BAD_GROUP="$1" FIXTURE_BAD_FLAGS="$2" "$zen" import-c fixture.h ready \
        -o "$work/bad.z" --pkg=fixture >"$work/out" 2>"$work/error"; then
        echo "unexpected success with malformed $1" >&2
        exit 1
    fi
    grep -Fxq 'invalid pkg-config output for fixture' "$work/error"
    test ! -e "$work/bad.z" && test ! -e "$work/bad.zh"
}
reject_flags --cflags "-I'unterminated"
reject_flags --libs '-Ltrailing\'
if "$zen" import-c fixture.h ready -o "$work/bad.z" --pkg=-oops >"$work/out" 2>"$work/error"; then
    echo "unexpected option in place of a package name" >&2
    exit 1
fi
grep -Fxq 'invalid system library name: -oops' "$work/error"
api="$work/src/math_api.z"
"$zen" import-c fixture.h add_numbers scale set_offset ready ticks flipped translate open_handle read_handle poll_event change number update -o "$api" --pkg=fixture
grep -Fxq 'add_numbers*: (arg0: i32, arg1: i32) i32' "${api}h"
"$zen" import-c fixture.h Dimensions -o "$work/dimensions.z" --pkg=fixture
grep -Fxq 'Dimensions* = { x*: i32, y*: i32 }' "$work/dimensions.zh"
for target in js wat mac-arm64 mac-object; do
    if "$zen" --emit="$target" --header "${api}h" "$api" > "$work/foreign" 2>"$work/error"; then
        echo "unexpected typed C adapter for $target" >&2
        exit 1
    fi
    test -s "$work/error"
done
"$zen" import-c fixture.h Event_pair_Record Event_payload_Array Event_pair Event_from_pair -o "$work/members.z" --pkg=fixture
grep -Fq 'Event_pair*: (arg0: Event) Event_pair_Record' "$work/members.zh"
grep -Fxq 'ticks*: () u32' "${api}h"
grep -Fxq 'set_offset*: (arg0: u16) void' "${api}h"
grep -Fxq 'translate*: (arg0: MutPtr<Point>, arg1: Ptr<Point>) void' "${api}h"
grep -Fxq 'open_handle*: (arg0: Slice<u8>) Handle' "${api}h"
grep -Fxq 'native_add_numbers: (arg0: i32, arg1: i32) i32 = ffi(c.symbol("fixture.h", "add_numbers"))' "$api"
build=$("$zen" build "$work/build.z" --pkg=fixture -o "$work/packages")
"$build/targets/client/client"
build=$("$zen" build "$work/build.z" -o "$work/explicit" -- "-I$work/include dir" -- "-L$work/lib dir" -lfixture)
"$build/targets/client/client"
# The declared library supplies the headers to its own target and the
# archive to its consumers. No command-line package is needed.
cat > "$work/declared.z" <<'EOF'
math_api = StaticLibrary(source: "src/math_api.z", header: "src/math_api.zh", libraries: ["fixture"])
client = Executable(source: "src/main.z", dependencies: [math_api])
EOF
build=$("$zen" build "$work/declared.z" -o "$work/declared")
"$build/targets/client/client"
if [ -n "${2:-}" ]; then
    # The C++ bootstrap supports floating-point entry only on Linux ARM64.
    # Generate a second interface with only the integer operation.
    mkdir "$work/seed"
    "$zen" import-c fixture.h add_numbers -o "$work/seed/math_api.z" --pkg=fixture
    cat > "$work/src/integer.z" <<'EOF'
{add_numbers} = @pkg.local.math_api
main* = () u8 {
    add_numbers(22, 20) == 42 ? 0
    1
}
EOF
    sed -e 's/src\/main.z/src\/integer.z/' -e 's/src\/math_api/seed\/math_api/g' "$work/declared.z" > "$work/seed.z"
    build=$("$2" build "$work/seed.z" -o "$work/bootstrap")
    "$build/targets/client/client"
fi
if command -v pkg-config >/dev/null 2>&1; then
    cat > "$work/fixture.pc" <<'EOF'
Name: fixture
Description: Scalar import test
Version: 1
Cflags: -I"${pcfiledir}/include dir"
Libs: -L"${pcfiledir}/lib dir" -lfixture
EOF
    (
        export PKG_CONFIG=pkg-config PKG_CONFIG_LIBDIR="$work" PKG_CONFIG_PATH="$work"
        "$zen" import-c fixture.h ready -o "$work/discovered.z" --pkg=fixture
        build=$("$zen" build "$work/declared.z" -o "$work/discovered")
        "$build/targets/client/client"
    )
fi

# A failed request must leave neither partial bindings nor changed user files.
reject() {
    if "$zen" import-c fixture.h "$@" -- "-I$work/include dir" > "$work/out" 2> "$work/error"; then
        echo "unexpected import-c success for $*" >&2
        exit 1
    fi
    test -s "$work/error"
}
for symbol in unsupported unsupported_result unsupported_record callback variable missing Event_missing add_numbers; do
    reject add_numbers "$symbol" -o "$work/bad.z"
    test ! -e "$work/bad.z"
    test ! -e "$work/bad.zh"
done
echo 'untouched' > "$work/existing.zh"
reject add_numbers -o "$work/existing.z"
test ! -e "$work/existing.z"
grep -Fxq 'untouched' "$work/existing.zh"
"$zen" import-c fixture.h ready -o "$work/manual.z" -- "-I$work/include dir"
grep -Fxq 'ready*: () bool' "$work/manual.zh"
echo 'C scalar, nested record, union, pointer and handle imports, package discovery, manual linking and rejection checks passed.'
