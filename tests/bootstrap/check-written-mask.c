#include <stdint.h>
#include <stdio.h>

extern uint8_t zen_tag_flags(uint8_t tag);
extern _Bool zen_byte_equals(uint8_t left, uint8_t right);
extern _Bool zen_byte_less_zero(uint8_t byte);
extern _Bool zen_guarded_byte_equals(uint8_t byte, uint8_t expected);

int main(void) {
    for (unsigned input = 0; input <= UINT8_MAX; ++input) {
        if (zen_tag_flags((uint8_t)input) != (input & 0x1f)) return 1;
        if (zen_byte_less_zero((uint8_t)input)) return 1;
        for (unsigned other = 0; other <= UINT8_MAX; ++other) {
            if (zen_byte_equals((uint8_t)input, (uint8_t)other) != (input == other)) return 1;
            if (zen_guarded_byte_equals((uint8_t)input, (uint8_t)other) !=
                    (((input & 0x1f) == 0 ? input : (input & 0x1f) | 0x80) == other)) return 1;
        }
    }
    puts("Zen-written C passed for all 65,536 byte pairs with locals and early returns.");
    return 0;
}
