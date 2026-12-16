"""Compile the actual EP0 handler with a mocked TinyUSB control transfer."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "usbdm.c").read_text()
start = source.index("static uint8_t ms_compat_id")
end = source.index("USBDM_ErrorCode send_USB_error_response", start)
handler = source[start:end]
harness = r"""
#include <stdint.h>
#include <stdbool.h>
#include <assert.h>
#include <string.h>
typedef struct {
  union {
    uint8_t bmRequestType;
    struct { unsigned recipient:5, type:2, direction:1; } bmRequestType_bit;
  };
  uint8_t bRequest;
  uint16_t wValue, wIndex, wLength;
} tusb_control_request_t;
#define CONTROL_STAGE_SETUP 0
#define TUSB_REQ_TYPE_VENDOR 2
#define TU_VERIFY(x) do { if (!(x)) return false; } while (0)
#define CMD_USBDM_GET_VER 12
#define BDM_RC_OK 0
#define VERSION_SW 0x4c
#define VERSION_HW 0x80
static uint8_t response[40];
static unsigned transferred;
static bool tud_control_xfer(uint8_t port, const tusb_control_request_t *req,
                             void *data, uint16_t len) {
  (void)port;
  transferred = len < req->wLength ? len : req->wLength;
  assert(transferred <= sizeof(response));
  memcpy(response, data, transferred);
  return true;
}
"""
tests = r"""
int main(void) {
  tusb_control_request_t req = {
    .bmRequestType=0xc0, .bRequest=0x30, .wIndex=4, .wLength=40
  };
  assert(tud_vendor_control_xfer_cb(0,0,&req));
  assert(transferred==40 && response[0]==40 && response[5]==1);
  assert(response[6]==4 && response[8]==1 && response[16]==0);
  assert(memcmp(response+18,"WINUSB\0\0",8)==0);
  for (int i=26;i<40;i++) assert(response[i]==0);
  req.wLength=16;
  assert(tud_vendor_control_xfer_cb(0,0,&req) && transferred==16);
  req.wLength=0; assert(!tud_vendor_control_xfer_cb(0,0,&req));
  req.wLength=40; req.wValue=1; assert(!tud_vendor_control_xfer_cb(0,0,&req));
  req.wValue=0; req.wIndex=5; assert(!tud_vendor_control_xfer_cb(0,0,&req));
  req.wIndex=4; req.bmRequestType=0x40; assert(!tud_vendor_control_xfer_cb(0,0,&req));
  req.bmRequestType=0xc1; assert(!tud_vendor_control_xfer_cb(0,0,&req));
  req.bmRequestType=0xc0; req.bRequest=12; req.wLength=5;
  assert(tud_vendor_control_xfer_cb(0,0,&req) && transferred==5);
  req.bRequest=0xfe; assert(!tud_vendor_control_xfer_cb(0,0,&req));
  return 0;
}
"""
with tempfile.TemporaryDirectory() as directory:
    c = Path(directory) / "test.c"
    exe = Path(directory) / "test"
    c.write_text(harness + handler + tests)
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                    "-fsanitize=undefined", str(c), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print("WinUSB descriptor tests passed")
