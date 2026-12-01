/* Freestanding operations emitted by Clang for C aggregate copies and zeroing. */
#include "brillo.h"
/* The Windows 10 loader seeds this cookie from the PE load-config directory
   before entering our program. Clang uses it for stack-protected functions. */
#ifdef _WIN64
uintptr_t __stack_chk_guard=0x00002b992ddfa232ull;
#else
uintptr_t __stack_chk_guard=0xbb40e64eu;
#endif
const IMAGE_LOAD_CONFIG_DIRECTORY _load_config_used={
    .Size=sizeof(IMAGE_LOAD_CONFIG_DIRECTORY),
    .SecurityCookie=(ULONG_PTR)&__stack_chk_guard
};
__attribute__((noreturn)) void __stack_chk_fail(void) {
    __fastfail(FAST_FAIL_STACK_COOKIE_CHECK_FAILURE);
}
void *memcpy(void *dst,const void *src,size_t count) {
    unsigned char *d=dst; const unsigned char *s=src;
    for (size_t i=0;i<count;i++) d[i]=s[i];
    return dst;
}
void *memset(void *dst,int value,size_t count) {
    unsigned char *d=dst;
    for (size_t i=0;i<count;i++) d[i]=(unsigned char)value;
    return dst;
}
