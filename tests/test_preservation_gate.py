"""Exercise the actual preservation memory handler with mocked BDM reads.

This test compiles the production gate and memory-read handler, with the
real security classifier. It does not simulate electrical behavior or
exercise the outer USB dispatcher. No physical target is used.
"""
import pathlib
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
MOCK = r"""
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include "security_qg8.h"
#define USBDM_READ_ONLY 1
#define MAX_COMMAND_SIZE 254
#define MS_FAST 128
#define BDM_RC_OK 0
#define BDM_RC_ILLEGAL_PARAMS 1
#define BDM_RC_NO_CONNECTION 5
#define BDM_RC_BKGD_TIMEOUT 20
#define BDM_RC_FEATURE_NOT_SUPPORTED 32
#define BDM_RC_SECURED 50
static uint8_t response_size;
static unsigned reads, flash_reads, fail_at;
static uint8_t id, fopt, second_fopt;
static bool failed;
static bool bdm_has_error(void) { return failed; }
static void bdm_cmd_read_byte(uint8_t high, uint8_t low, uint8_t *out)
{
    unsigned address = ((unsigned)high << 8) | low;
    ++reads;
    if (address >= 0xE000) ++flash_reads;
    if (reads == fail_at) { failed = true; return; }
    switch (address) {
        case 0x1806: *out = 0; break;
        case 0x1807: *out = id; break;
        case 0x1821: *out = reads > 4 ? second_fopt : fopt; break;
        case 0x1824: *out = 0xFF; break;
        default: *out = 0xA5; break;
    }
}
"""
HARNESS = r"""
static void reset(void)
{
    reads=flash_reads=fail_at=0; failed=false;
    id=9; fopt=second_fopt=2; response_size=1;
}
static int read_block(unsigned address, unsigned count)
{
    uint8_t buf[MAX_COMMAND_SIZE] = {8,33,1,count,0,0,address>>8,address};
    return _cmd_usbdm_read_mem(buf);
}
int main(void)
{
    reset();
    assert(read_block(0xE000, 4)==BDM_RC_OK);
    assert(reads==12 && flash_reads==4 && response_size==5);
    for (unsigned bits=0; bits<4; ++bits) {
        if(bits==2) continue;
        reset(); fopt=second_fopt=bits;
        assert(read_block(0xE000,4)==BDM_RC_SECURED && flash_reads==0);
    }
    reset(); id=0;
    assert(read_block(0xE000,4)==BDM_RC_NO_CONNECTION && flash_reads==0);
    reset(); second_fopt=3;
    assert(read_block(0xE000,4)==BDM_RC_NO_CONNECTION && flash_reads==0);
    reset(); fopt=second_fopt=0xFF;
    assert(read_block(0xE000,4)==BDM_RC_NO_CONNECTION && flash_reads==0);
    for(unsigned i=1;i<=8;++i) {
        reset(); fail_at=i;
        assert(read_block(0xE000,4)==BDM_RC_BKGD_TIMEOUT);
        assert(flash_reads==0 && reads==i);
    }
    reset(); fail_at=10;
    assert(read_block(0xE000,4)==BDM_RC_BKGD_TIMEOUT && flash_reads==2);
    reset();
    assert(read_block(0x1821,1)==BDM_RC_OK && reads==1 && flash_reads==0);
    reset();
    assert(read_block(0x1821,2)==BDM_RC_FEATURE_NOT_SUPPORTED && reads==0);
    assert(read_block(0x0000,1)==BDM_RC_FEATURE_NOT_SUPPORTED && reads==0);
    assert(read_block(0xFFFF,2)==BDM_RC_FEATURE_NOT_SUPPORTED && reads==0);
    reset();
    assert(read_block(0xFFFF,1)==BDM_RC_OK && flash_reads==1);
    /* A successful prior read must not authorize another target. */
    reset(); assert(read_block(0xE000,1)==BDM_RC_OK);
    reset(); fopt=second_fopt=3;
    assert(read_block(0xE000,1)==BDM_RC_SECURED && flash_reads==0);
    return 0;
}
"""
source = (ROOT / "cmd_proc.c").read_text()
start = source.index("#if USBDM_READ_ONLY\n/**")
with tempfile.TemporaryDirectory() as directory:
    p = pathlib.Path(directory)
    c = p / "gate.c"
    c.write_text(MOCK + source[start:] + "\n" + HARNESS)
    exe = p / "gate"
    subprocess.run(["cc","-std=c11","-Wall","-Wextra","-Werror",
                    "-fsanitize=undefined","-I",str(ROOT),str(c),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print("Preservation gate regression assertions passed")
