/**
 * Host-side tests for the pure QG8 classification helper.
 * No target communication or flash operations occur in this executable.
 */
#include <assert.h>
#include "../security_qg8.h"

int main(void)
{
    qg8_security_sample_t a = {true, 0x00, 0x09, 0x02, 0xFF};
    qg8_security_sample_t b = a;

    /* Exercise every possible FOPT byte, including reserved-bit errors. */
    for (unsigned value = 0; value < 256; ++value) {
        a.fopt = b.fopt = (uint8_t)value;
        qg8_security_state_t expected =
            (value & 0x3Cu) ? QG8_SECURITY_UNKNOWN :
            ((value & 3u) == 2u ? QG8_SECURITY_UNSECURED :
                                  QG8_SECURITY_SECURED);
        assert(qg8_classify_security(a, b) == expected);
    }

    a.fopt = b.fopt = 0x02;
    b.transport_ok = false;
    assert(qg8_classify_security(a, b) == QG8_SECURITY_UNKNOWN);
    b = a;
    b.sdidl = 0;
    assert(qg8_classify_security(a, b) == QG8_SECURITY_UNKNOWN);
    b = a;
    b.fopt = 3;
    assert(qg8_classify_security(a, b) == QG8_SECURITY_UNKNOWN);
    b = a;
    b.fprot = 0;
    assert(qg8_classify_security(a, b) == QG8_SECURITY_UNKNOWN);
    b = a;
    b.sdidh = 0xF0; /* Upper nibble is not the family identifier. */
    assert(qg8_classify_security(a, b) == QG8_SECURITY_UNSECURED);

    /* Block protection and readout security are independent. */
    a.fprot = b.fprot = 0;
    assert(qg8_classify_security(a, b) == QG8_SECURITY_UNSECURED);
    return 0;
}
