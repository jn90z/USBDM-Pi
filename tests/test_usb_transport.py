"""Compile the production USB transport against minimal hardware mocks.

No Pico SDK or connected MCU is needed. The harness exercises the actual
receive and response functions, not a reimplementation of their logic.
USB packet delivery is simulated; hardware endpoint behavior remains untested.
"""
import pathlib
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]

# Only the platform-facing includes are replaced. Keep the transport body
# exactly as compiled on the Pico so changes to it are exercised by tests.
MOCK = r"""
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <assert.h>
typedef uint64_t absolute_time_t;
typedef int USBDM_ErrorCode;
#define MAX_COMMAND_SIZE 254
#define BDM_IN_EP_MAXSIZE 64
#define BDM_RC_OK 0
#define BDM_RC_ILLEGAL_PARAMS 1
#define BDM_RC_BUSY 3
static uint64_t now;
static uint8_t input[64], output[512], request[254];
static size_t input_len, output_len, room, calls;
static absolute_time_t make_timeout_time_ms(unsigned n) { return now+n; }
static bool time_reached(absolute_time_t t) { return now>=t; }
static size_t tud_vendor_read(void *p, size_t n) {
    assert(input_len<=n); memcpy(p,input,input_len);
    size_t len=input_len; input_len=0; return len;
}
static size_t tud_vendor_write_available(void) { return room; }
static size_t tud_vendor_write(const void *p, size_t n) {
    if(n>room) n=room;
    assert(output_len+n<=sizeof output);
    memcpy(output+output_len,p,n); output_len+=n; room-=n; return n;
}
static uint32_t tud_vendor_flush(void) { return 0; }
static void set_command_status(int code) { (void)code; }
static uint8_t command_exec(uint8_t *p,size_t received,size_t capacity) {
    assert(received==p[0] && capacity==sizeof(request));
    calls++; memcpy(request,p,received);
    p[0]=0; p[1]=0xA5; p[2]=0x5A; return 3;
}
USBDM_ErrorCode send_USB_error_response(USBDM_ErrorCode code, uint8_t size);
"""
HARNESS = r"""
static int feed(const uint8_t *p,size_t n) {
    assert(n<=sizeof input); memcpy(input,p,n); input_len=n;
    return receive_USB_command();
}
static void reset(void) {
    usbdm_reset_session(); now=0; calls=0; output_len=0; input_len=0; room=512;
}
int main(void) {
    reset();
    assert(receive_USB_command()==BDM_RC_BUSY && calls==0);
    assert(feed((uint8_t[]){0,1},2)==1 && calls==0);
    reset();
    assert(feed((uint8_t[]){255,1},2)==1 && calls==0);
    reset();
    assert(feed((uint8_t[]){2,1,9},3)==1 && calls==0);
    reset();
    assert(feed((uint8_t[]){5,1,0xAB},3)==3 && calls==0);
    assert(feed((uint8_t[]){0,0xCD,0xEF},3)==0 && calls==1);
    assert(request[2]==0xAB && request[3]==0xCD && request[4]==0xEF);
    reset();
    assert(feed((uint8_t[]){4,1},2)==3);
    now=1001;
    assert(feed((uint8_t[]){2,1},2)==0 && calls==1);
    reset(); room=0;
    assert(feed((uint8_t[]){2,1},2)==0 && calls==1 && output_len==0);
    room=1; assert(usbdm_service_tx() && output_len==1);
    room=2; assert(!usbdm_service_tx() && output_len==3);
    assert(output[0]==0 && output[1]==0xA5 && output[2]==0x5A);
    reset(); room=0;
    assert(feed((uint8_t[]){2,1},2)==0);
    usbdm_reset_session(); room=512;
    assert(!usbdm_service_tx() && output_len==0);
    return 0;
}
"""

class TransportTests(unittest.TestCase):
    def test_production_transport(self):
        source = (ROOT / "usbdm.c").read_text()
        # Omit USB control endpoint callback, which requires TinyUSB types.
        start = source.index("static uint8_t command_buffer")
        stop = source.index("/* Microsoft OS 1.0 extended compatible ID descriptor")
        error_start = source.index("USBDM_ErrorCode send_USB_error_response(", stop)
        error_end = source.index("#endif", error_start)
        body = source[start:stop] + source[error_start:error_end]
        with tempfile.TemporaryDirectory() as directory:
            path = pathlib.Path(directory)
            cfile = path / "transport.c"
            cfile.write_text(MOCK + body + HARNESS)
            binary = path / "transport"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-fsanitize=undefined", str(cfile), "-o", str(binary)], check=True)
            subprocess.run([str(binary)], check=True)

if __name__ == "__main__":
    unittest.main()
