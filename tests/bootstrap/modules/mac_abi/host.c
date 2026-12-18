#include <stddef.h>
#include <stdint.h>

typedef struct { uint8_t a, b, c; } Pack;
typedef struct { uint8_t n; } Tiny;
typedef struct { uint16_t a, b, c, d, e; } Wide;
typedef struct { size_t x, y, z; } Large;

extern size_t zen_digits(size_t, size_t, size_t, size_t, size_t, size_t, size_t, size_t,
                         Pack, uint8_t, Pack, uint8_t);
extern size_t zen_send(void);

size_t zen_inspect_stack(size_t a, size_t b, size_t c, size_t d, size_t e, size_t f, size_t g, size_t h,
                         uint8_t x, uint16_t w, uint8_t y, Pack p, uint8_t k, Tiny t, Wide q,
                         uint8_t l, Large r, uint8_t tail) {
    return a == 1 && b == 2 && c == 3 && d == 4 && e == 5 && f == 6 && g == 7 && h == 8 &&
        x == 9 && w == 1000 && y == 11 && p.c == 14 && k == 15 && t.n == 16 &&
        q.e == 21 && l == 22 && r.z == 25 && tail == 26;
}

typedef struct { double x, y; } Pair;
typedef struct { Pair pair; double z; } Triple;
typedef struct { float a, b, c; } Floats;
extern Pair zen_swap(Pair);
extern Triple zen_triples(Triple, Triple, Triple);
extern float zen_sum_stack(float, float, float, float, float, float, float, float, float, Floats, float);

Triple zen_permute(Triple a, Triple b, Triple c) {
    return (Triple){{a.pair.y, b.z}, c.pair.x};
}

int main(void) {
    Pair p = zen_swap((Pair){3, 6});
    if (p.x != 6 || p.y != 3) return 3;
    Triple v = zen_triples((Triple){{1,2},3}, (Triple){{4,5},6}, (Triple){{7,8},9});
    if (v.pair.x != 3 || v.pair.y != 8 || v.z != 4) return 4;
    if (zen_sum_stack(1,2,3,4,5,6,7,8,9, (Floats){10,11,12}, 13) != 55) return 5;
    if (zen_digits(1, 2, 3, 4, 5, 6, 7, 8, (Pack){1, 2, 3}, 4, (Pack){5, 6, 7}, 8) != 8643)
        return 1;
    return zen_send() == 1 ? 0 : 2;
}
