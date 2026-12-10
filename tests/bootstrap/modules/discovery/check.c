#include <stddef.h>

struct zen_record_Token { size_t field_code; };
struct zen_record_Box { struct zen_record_Token field_token; };
size_t zen_read_code(struct zen_record_Box box);

int main(void) {
    return zen_read_code((struct zen_record_Box){{42}}) == 42 ? 0 : 1;
}
