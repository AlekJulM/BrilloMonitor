/* i686 lacks a 64/64 integer divide. Clang calls these freestanding helpers.
   x64 and ARM64 use their hardware division instruction and omit this file. */
#include <stdint.h>

uint64_t __udivdi3(uint64_t n, uint64_t d) {
    if (!d) __builtin_trap();
    uint64_t bit=1, quotient=0;
    while (d <= (n>>1)) { d<<=1; bit<<=1; }
    do {
        if (n>=d) { n-=d; quotient|=bit; }
        d>>=1; bit>>=1;
    } while (bit);
    return quotient;
}
int64_t __divdi3(int64_t n,int64_t d) {
    uint64_t a=(uint64_t)n,b=(uint64_t)d;
    uint64_t value=__udivdi3(n<0?0-a:a,d<0?0-b:b);
    return (int64_t)((n<0)!=(d<0)?0-value:value);
}
