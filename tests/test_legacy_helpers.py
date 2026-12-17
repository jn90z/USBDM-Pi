"""Exercise the real legacy conversion helpers without the Pico SDK."""
from pathlib import Path
import subprocess
import tempfile
root = Path(__file__).resolve().parents[1]
source = (root / "functions.c").read_text()
body = source[source.index("size_t count_commands"):]
prefix = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
typedef unsigned uint;
#define NEW_LINE '\r'
size_t count_char(const char *str, char c);
int hex2int(char ch);
"""
tests = r"""
int main(void) {
    uint32_t v=123;
    uint8_t b=0;
    assert(convert_to_hex("FFFFFFFF",&v) && v==UINT32_MAX);
    assert(!convert_to_hex("100000000",&v) && v==UINT32_MAX);
    assert(!convert_to_hex("-1",&v) && !convert_to_hex("G",&v));
    assert(!convert_to_hex(NULL,&v) && !convert_to_hex("01",NULL));
    assert(nibble2byte(15,15,&b) && b==255);
    assert(!nibble2byte(16,0,&b) && b==255);
    uint bits[33]={0};bits[31]=1;
    assert(array2dec(bits,32,false,&v) && v==0x80000000u);
    assert(array2dec(bits,32,true,&v) && v==1);
    assert(!array2dec(bits,33,false,&v));
    bits[0]=2;assert(!array2dec(bits,32,false,&v));
    assert(!array2dec(NULL,1,false,&v));
    assert(count_char("abcaa",'a')==3 && count_char(NULL,'a')==0);
    assert(is_output_data_valid("aF") && !is_output_data_valid("zz"));
    assert(is_input_data_valid("??") && !is_input_data_valid("00"));
    char buffer[3];
    assert(!get_string(buffer,sizeof buffer) && strcmp(buffer,"ab")==0);
    assert(get_string(buffer,sizeof buffer) && strcmp(buffer,"x")==0);
    return 0;
}
"""
with tempfile.TemporaryDirectory() as d:
    p=Path(d)
    c=p/"helpers.c";c.write_text(prefix+body+tests)
    exe=p/"helpers"
    subprocess.run(["cc","-std=c11","-Wall","-Wextra","-Werror","-fsanitize=undefined",
                    str(c),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],input=b"abcd\nx\n",check=True)
print("Legacy helper boundary regressions passed")
