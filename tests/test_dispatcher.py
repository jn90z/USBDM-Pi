"""Compile the production dispatcher with instrumented handler stubs.

This checks command admission and response framing, not the target
transport. The separate preservation gate suite tests actual memory reads.
Command identifiers are extracted from the production dispatch comments;
error constants are symbolic test values, not a wire ABI assertion.
"""
import pathlib
import re
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
source = (ROOT / "cmd_proc.c").read_text()
start = source.index("static USBDM_ErrorCode command_status")
end = source.index("// USB COMMAND FUNCTIONS", start)
body = source[start:end]
commands = re.findall(r"case (CMD_USBDM_\w+):\s*//\s*(\d+)", body)
names = dict(commands)
assert len(names) >= 20, "Dispatcher command map changed"
handlers = dict(re.findall(r"command_status = (_cmd_usbdm_\w+)\((command_buffer|)\);", body))
prefix = r"""
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#define USBDM_READ_ONLY 1
#define USBDM_ENABLE_DIAGNOSTICS 1
#include "probe_diag.h"
#include "wire_types.h"
static bool diag_active;
static uint8_t diag_mode;
bool probe_diag_active(void){return diag_active;}
uint8_t probe_diag_mode(void){return diag_mode;}
void probe_diag_snapshot(bool *running,uint8_t *mode){*running=diag_active;*mode=diag_mode;}
bool probe_diag_start(uint8_t m){diag_active=true;diag_mode=m;return true;}
void probe_diag_stop(void){diag_active=false;diag_mode=0;}
#define MAX_COMMAND_SIZE 254
#define MS_Byte 1
#define T_HCS08 1
#define BDM_TARGET_VDD_OFF 0
enum { BDM_RC_OK, BDM_RC_ILLEGAL_PARAMS, BDM_RC_FEATURE_NOT_SUPPORTED,
       BDM_RC_BKGD_TIMEOUT, BDM_RC_FAIL, BDM_RC_BUSY };
typedef uint8_t USBDM_ErrorCode;


static unsigned calls;
static bool failed, inject_failure;
static void bdm_clear_error(void) { failed = false; }
static bool bdm_has_error(void) { return failed; }
"""
prefix += "\n".join(f"#define {name} {value}" for name, value in names.items()) + "\n"
for name, arg in handlers.items():
    signature = "uint8_t *buf" if arg else "void"
    unused = "(void)buf;" if arg else ""
    prefix += f"static uint8_t {name}({signature}) {{ {unused} ++calls; failed=inject_failure; return BDM_RC_OK; }}\n"
harness = r"""
static void expect(uint8_t *buf, unsigned status, unsigned count)
{
    calls=0;
    assert(command_exec(buf,buf[0],MAX_COMMAND_SIZE)==1);
    assert(buf[0]==status);
    assert(calls==count);
}
int main(void)
{
    uint8_t buf[MAX_COMMAND_SIZE];
    memset(buf,0,sizeof(buf));
    assert(command_exec(NULL,0,0)==0);
    assert(command_exec(buf,0,0)==0);
    assert(command_exec(buf,1,sizeof(buf))==1 && buf[0]==BDM_RC_ILLEGAL_PARAMS);
    buf[0]=2;assert(command_exec(buf,2,1)==1 && buf[0]==BDM_RC_ILLEGAL_PARAMS);
    buf[0]=3;assert(command_exec(buf,2,sizeof(buf))==1 && buf[0]==BDM_RC_ILLEGAL_PARAMS);
    /* Exhaust the command byte space using complete, valid-sized requests.
     * Only explicitly admitted read/configuration handlers may be reached. */
    for(unsigned cmd=0;cmd<256;++cmd){
        memset(buf,0,sizeof(buf)); buf[0]=32; buf[1]=cmd;
        buf[2]=1; buf[3]=1; buf[6]=0xE0;
        switch(cmd){
          case 0: continue; /* Returns previous command status. */
          case PROBE_DIAG_QUERY: case PROBE_DIAG_START: case PROBE_DIAG_STOP:
            expect(buf,BDM_RC_ILLEGAL_PARAMS,0); break;
          case 1: case 4: case 5: case 15: case 17: case 20:
          case 27: case 31: case 33:
            expect(buf,BDM_RC_OK,1); break;
          default: expect(buf,BDM_RC_FEATURE_NOT_SUPPORTED,0); break;
        }
    }
    /* Confirmed diagnostic commands never call a target handler. */
    memset(buf,0,sizeof(buf)); buf[0]=2; buf[1]=PROBE_DIAG_QUERY;
    assert(command_exec(buf,buf[0],MAX_COMMAND_SIZE)==6 && buf[0]==BDM_RC_OK && buf[1]=='P' && buf[2]=='D' && buf[3]==1 && !buf[4]);
    buf[0]=4;buf[1]=PROBE_DIAG_START;buf[2]=PROBE_HIGH;buf[3]=0;
    expect(buf,BDM_RC_ILLEGAL_PARAMS,0);assert(!diag_active);
    buf[0]=4;buf[3]=PROBE_DIAG_CONFIRM;expect(buf,BDM_RC_OK,0);assert(diag_active);
    buf[0]=4;expect(buf,BDM_RC_BUSY,0);
    for(unsigned cmd=0;cmd<256;cmd++) {
        if(cmd==PROBE_DIAG_QUERY || cmd==PROBE_DIAG_START || cmd==PROBE_DIAG_STOP) continue;
        buf[0]=32;buf[1]=cmd;expect(buf,BDM_RC_BUSY,0);
    }
    buf[0]=2;buf[1]=PROBE_DIAG_STOP;expect(buf,BDM_RC_OK,0);assert(!diag_active);
    /* Explicit VDD-off is accepted without reaching a target handler. */
    memset(buf,0,sizeof(buf)); buf[0]=4; buf[1]=2;
    expect(buf,BDM_RC_OK,0);
    buf[0]=4; buf[1]=2; buf[2]=1;
    expect(buf,BDM_RC_FEATURE_NOT_SUPPORTED,0);
    buf[0]=3; buf[1]=1; buf[2]=2;
    expect(buf,BDM_RC_FEATURE_NOT_SUPPORTED,0);
    /* Truncated requests, missing write payload, and address overflow. */
    memset(buf,0,sizeof(buf)); buf[0]=7; buf[1]=33;
    expect(buf,BDM_RC_ILLEGAL_PARAMS,0);
    buf[0]=8; buf[1]=32; buf[2]=1; buf[3]=1;
    expect(buf,BDM_RC_ILLEGAL_PARAMS,0);
    buf[0]=8; buf[1]=33; buf[3]=2; buf[6]=255; buf[7]=255;
    expect(buf,BDM_RC_ILLEGAL_PARAMS,0);
    buf[0]=8; buf[1]=33; buf[3]=1; buf[4]=1;
    expect(buf,BDM_RC_ILLEGAL_PARAMS,0);
    /* A transport failure becomes a status-only error reply. */
    memset(buf,0,sizeof(buf)); buf[0]=2; buf[1]=15;
    inject_failure=true;
    expect(buf,BDM_RC_BKGD_TIMEOUT,1);
    inject_failure=false;
    buf[0]=2; buf[1]=15;
    expect(buf,BDM_RC_OK,1);
    return 0;
}
"""
with tempfile.TemporaryDirectory() as directory:
    path=pathlib.Path(directory)
    c=path/"dispatcher.c"
    c.write_text(prefix+body+harness)
    exe=path/"dispatcher"
    subprocess.run(["cc","-std=c11","-Wall","-Wextra","-Werror",
                    "-fsanitize=undefined","-I",str(ROOT),str(c),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print("Dispatcher preservation regressions passed")
