"""Compile production diagnostic with simulated GPIO, alarm and BDM ownership.
Hardware waveform tolerances and USB disconnect detection require bench tests.
"""
from pathlib import Path
import subprocess
import tempfile
root = Path(__file__).resolve().parents[1]
source = (root / "probe_diag.c").read_text()
body = source[source.index("#if USBDM_ENABLE_DIAGNOSTICS"):]
mock = r"""
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "probe_diag.h"
#define USBDM_ENABLE_DIAGNOSTICS 1
#define DATA_PIN 15
#define GPIO_IN 0
#define GPIO_OUT 1
typedef int alarm_id_t;
typedef int64_t (*callback)(alarm_id_t, void *);
static uint64_t now;
static bool output, pin, fail_alarm;
static unsigned parks, cancels;
static uint64_t delay;
static callback cb;
static uint32_t save_and_disable_interrupts(void){return 0;}
static void restore_interrupts(uint32_t irq){(void)irq;}
static void gpio_init(unsigned p){assert(p==15);output=false;}
static void gpio_set_dir(unsigned p,bool d){assert(p==15);output=d;}
static void gpio_disable_pulls(unsigned p){assert(p==15);}
static void gpio_put(unsigned p,bool v){assert(p==15);pin=v;}
static void bdm_probe_release(void){parks++;output=false;}
static uint64_t time_us_64(void){return now;}
static void busy_wait_us_32(unsigned t){now+=t;}
static void busy_wait_at_least_cycles(unsigned t){(void)t;}
static uint64_t from_us_since_boot(uint64_t t){return t;}
static alarm_id_t add_alarm_at(uint64_t t,callback fn,void *arg,bool fire){
    (void)arg;(void)fire;delay=t-now;cb=fn;return fail_alarm?-1:1;
}
static bool cancel_alarm(alarm_id_t id){assert(id==1);cancels++;return true;}
"""
harness = r"""
int main(void){
    assert(!probe_diag_active());
    probe_diag_stop(); assert(!parks && !cancels);
    assert(!probe_diag_start(6));
    fail_alarm=true; assert(!probe_diag_start(PROBE_HIGH) && !output);
    fail_alarm=false;
    for(unsigned m=0;m<=PROBE_SYNC;m++){
        now=100;assert(probe_diag_start(m));assert(probe_diag_active());
        assert(probe_diag_mode()==m);
        bool running=false; uint8_t snapshot=255;
        probe_diag_snapshot(&running,&snapshot);
        assert(running && snapshot==m);
        assert(!probe_diag_start(PROBE_HIGH));
        assert(output==(m!=PROBE_HIZ && m!=PROBE_SYNC));
        if(m==PROBE_HIGH || m==PROBE_LOW)assert(pin==(m==PROBE_HIGH));
        if(m==PROBE_1HZ || m==PROBE_1KHZ){
            assert(delay==(m==PROBE_1HZ?500000:500));
            assert(pin);now+=delay;assert(cb(1,NULL)==-(int64_t)delay);assert(!pin);
        }
        now=100+PROBE_DIAG_MAX_US;assert(cb(1,NULL)==0);
        assert(!output && !probe_diag_active() && probe_diag_mode()==PROBE_HIZ);
    }
    assert(probe_diag_start(PROBE_HIGH));probe_diag_stop();
    assert(!output && !probe_diag_active() && cancels==1);
    assert(cb(1,NULL)==0);
    return 0;
}
"""
with tempfile.TemporaryDirectory() as d:
    p = Path(d)
    c = p / "diag.c"
    c.write_text(mock + body + harness)
    exe = p / "diag"
    subprocess.run(["cc","-std=c11","-Wall","-Wextra","-Werror","-fsanitize=undefined",
                    "-I",str(root),str(c),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print("Probe diagnostic GPIO, lease and stop regressions passed")
