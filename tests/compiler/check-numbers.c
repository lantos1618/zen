#include <float.h>
#include <math.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

int8_t zen_literal_i8(void);
int16_t zen_literal_i16(void);
int32_t zen_literal_i32(void);
int64_t zen_literal_i64(void);
ptrdiff_t zen_literal_isize(void);
uint64_t zen_literal_u64(void);
size_t zen_widen_shift(uint32_t);
size_t zen_widen_u64(uint64_t);
bool zen_signed_order(int32_t);
int16_t zen_signed_sub(int16_t, int16_t);
int32_t zen_signed_mul(int32_t, int32_t);
uint32_t zen_add_u32(uint32_t, uint32_t);
uint8_t zen_sub_u8(uint8_t, uint8_t);
uint16_t zen_mul_u16(uint16_t, uint16_t);
int64_t zen_divide_i64(int64_t, int64_t);
int64_t zen_remainder_i64(int64_t, int64_t);
uint64_t zen_divide_u64(uint64_t, uint64_t);
int8_t zen_negate_i8(int8_t);
float zen_mul_add_f32(float, float, float);
double zen_half_f64(double);
float zen_negative_zero(void);
float zen_negate_f32(float);
bool zen_literal_math(void);

static void signed_underflow(void) { (void)zen_signed_sub(INT16_MIN, 1); }
static void signed_overflow(void) { (void)zen_signed_mul(INT32_MAX, 2); }
static void add_overflow(void) { (void)zen_add_u32(UINT32_MAX, 1); }
static void sub_underflow(void) { (void)zen_sub_u8(0, 1); }
static void mul_overflow(void) { (void)zen_mul_u16(UINT16_MAX, UINT16_MAX); }
static void div_overflow(void) { (void)zen_divide_i64(INT64_MIN, -1); }
static void div_zero(void) { (void)zen_divide_u64(1, 0); }
static void rem_zero(void) { (void)zen_remainder_i64(1, 0); }
static void negate_overflow(void) { (void)zen_negate_i8(INT8_MIN); }

static bool traps(void (*operation)(void)) {
    int status;
    const pid_t child = fork();
    if (child == 0) {
        operation();
        _exit(0);
    }
    return child > 0 && waitpid(child, &status, 0) == child &&
           WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT;
}

int main(void) {
    if (zen_literal_i8() != INT8_MIN || zen_literal_i16() != INT16_MIN ||
        zen_literal_i32() != INT32_MIN || zen_literal_i64() != INT64_MIN ||
        zen_literal_isize() != PTRDIFF_MIN || zen_literal_u64() != UINT64_MAX) return 1;
    if (zen_widen_shift(3) != 0x80000000u || zen_widen_u64(UINT64_MAX) != SIZE_MAX ||
        !zen_signed_order(-1) || zen_signed_order(-2) || zen_signed_sub(-40, 2) != -42 ||
        zen_signed_mul(-6, 7) != -42 || !traps(signed_overflow) || !traps(signed_underflow)) return 1;
    if (zen_add_u32(20, 22) != 42 || zen_sub_u8(44, 2) != 42 || zen_mul_u16(7, 6) != 42 ||
        zen_divide_i64(-7, 3) != -2 || zen_remainder_i64(-7, 3) != -1 ||
        zen_remainder_i64(INT64_MIN, -1) != 0 || zen_divide_u64(UINT64_MAX, 2) != UINT64_MAX / 2 ||
        zen_negate_i8(-42) != 42) return 1;
    if (zen_mul_add_f32(0x1.000002p0f, 0x1.fffffcp-1f, -1.0f) != 0.0f ||
        zen_half_f64(DBL_MIN) != DBL_MIN / 2 || !signbit(zen_negative_zero()) ||
        !signbit(zen_negate_f32(0.0f)) || !zen_literal_math()) return 1;
    if (!traps(add_overflow) || !traps(sub_underflow) || !traps(mul_overflow) ||
        !traps(div_overflow) || !traps(div_zero) || !traps(rem_zero) || !traps(negate_overflow)) return 1;
    puts("Numeric widths, rounding, and arithmetic traps passed.");
    return 0;
}
