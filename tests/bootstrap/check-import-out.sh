#!/bin/sh
set -eu
zen=${1:?pass the Zen compiler}
root=$(CDPATH= cd "$(dirname "$0")/../.." && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/zen-import-out.XXXXXX")
trap 'rm -rf -- "$work"' EXIT
cc=${CC:-cc}
mkdir "$work/src"
cat > "$work/slots.h" <<'EOF'
typedef struct Window Window;
typedef struct Point { int x; } Point;
int replace(Window **, Point **, int **, void **, const char **);
int inspect(Window *, struct Point *const *, int *const *, void *const *, const char *const *);
void clear(Window **);
void too_deep(int ***);
int **borrowed_result(void);
EOF
cat > "$work/slots.c" <<'EOF'
#include "slots.h"
#include <stddef.h>
#include <string.h>
struct Window { int id; };
static Window windows[] = {{1}, {2}};
static Point point = {17};
static int number = 25;
int replace(Window **w, Point **p, int **n, void **v, const char **name) {
    if (!*w) {
        if (*p || *n || *v || *name) return -1;
        *w = windows;
        *p = &point;
        *n = &number;
        *v = &point;
        *name = "zen";
        return 1;
    }
    if (*w != windows || *p != &point || *n != &number || *v != &point || strcmp(*name, "zen")) return -2;
    *w = windows + 1;
    return 2;
}
int inspect(Window *w, struct Point *const *p, int *const *n, void *const *v, const char *const *name) {
    if (w != windows + 1 || *p != &point || *n != &number || *v != &point || strcmp(*name, "zen")) return -1;
    return (*p)->x + **n;
}
void clear(Window **w) { *w = NULL; }
EOF
cat > "$work/src/main.z" <<'EOF'
{Window, C_Ptr_Point, C_Ptr_i32, C_Ptr_void, C_ConstPtr_char, replace, inspect, clear} = @pkg.local.slots
main* = () u8 {
    w ::= Window(address: 0);
    p ::= C_Ptr_Point(address: 0);
    n ::= C_Ptr_i32(address: 0);
    v ::= C_Ptr_void(address: 0);
    name ::= C_ConstPtr_char(address: 0);
    replace(w, p, n, v, name) != 1 ? 1
    first = w.address;
    (first == 0 || p.address == 0 || n.address == 0 || v.address != p.address || name.address == 0) ? 2
    replace(w, p, n, v, name) != 2 ? 3
    (w.address == first || inspect(w, p, n, v, name) != 42) ? 4
    clear(w);
    w.address != 0 ? 5
    0
}
EOF
echo 'client = Executable(source: "src/main.z", local: "src")' > "$work/build.z"
"$cc" -std=c11 -O2 -c "$work/slots.c" -o "$work/slots.o"
api="$work/src/slots.z"
"$zen" import-c slots.h replace inspect clear -o "$api" -- "-I$work"
build=$("$zen" build "$work/build.z" -o "$work/out" -- "-I$work" -- "$work/slots.o")
"$build/targets/client/client"
for name in too_deep borrowed_result; do
    if "$zen" import-c slots.h "$name" -o "$work/bad.z" -- "-I$work" 2>"$work/error"; then
        echo "unexpected import of $name" >&2
        exit 1
    fi
    test ! -e "$work/bad.z" && test ! -e "$work/bad.zh"
done
# A stale qualifier must fail the generated C prototype check.
"$zen" --emit=c --header "${api}h" "$api" > "$work/api.c"
sed 's/const char \*\*/char **/' "$work/slots.h" > "$work/changed.h"
mv "$work/changed.h" "$work/slots.h"
if "$cc" -std=c11 -fsyntax-only -I"$root/src/host" -I"$work" "$work/api.c" 2>"$work/error"; then
    echo 'unexpected acceptance of a changed pointer qualification' >&2
    exit 1
fi
grep -q 'Zen C import signature mismatch' "$work/error"
echo 'C double pointer null, replacement, read-only slot and signature checks passed.'
