#include <stdint.h>

__attribute__((used, noinline)) uint32_t sbl1_fixture_entry(void)
{
    return UINT32_C(0x53424c31);
}
