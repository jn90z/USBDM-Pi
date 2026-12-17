#include <assert.h>
#include <stdint.h>
#include "../wire_types.h"
#include "../usbdm.h"
#include "../usbdm.h"
#include "../BDM_options.h"
#include "../BDM_options.h"
#include "../cmd_proc.h"
#include "../config.h"

int main(void)
{
    const uint8_t b[] = {0xff, 0x12, 0x34, 0xff};
    assert(usbdm_load_le16(b + 1) == 0x3412u);
    assert(usbdm_load_be16(b + 1) == 0x1234u);
    for (uint32_t v = 0; v <= UINT16_MAX; ++v) {
        const uint8_t le[] = {(uint8_t)v, (uint8_t)(v >> 8)};
        const uint8_t be[] = {le[1], le[0]};
        assert(usbdm_load_le16(le) == v);
        assert(usbdm_load_be16(be) == v);
    }
    _Static_assert(MAX_COMMAND_SIZE <= UINT8_MAX, "length fits wire");
    _Static_assert(USBDM_OPTIONS_WIRE_SIZE == 10u, "legacy options size");
    return 0;
}
