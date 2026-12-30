/* The few parts of a C library that libctru needs here. The shortcut is linked
   without the real one, which keeps it tiny. */
#include <3ds.h>

#include <stddef.h>

extern u32 __ctru_heap, __ctru_heap_size;
extern void (*__init_array_start[])(void), (*__init_array_end[])(void);
Result __sync_init(void);
void __system_allocateHeaps(void);
void initThreadVars(void *thread);
int main(void);

/* Room that libctru keeps for a C library's own notes. Nothing here uses it. */
static u64 notes[256];
void *c_notes __asm__("_impure_ptr") = notes;
u64 c_files[256] __asm__("__sf");
char *fake_heap_start, *fake_heap_end;

void *memcpy(void *to, const void *from, size_t n) { for (size_t i = 0; i < n; i++) ((char *)to)[i] = ((const char *)from)[i]; return to; }
void *memset(void *to, int value, size_t n) { for (size_t i = 0; i < n; i++) ((char *)to)[i] = (char)value; return to; }
size_t strnlen(const char *text, size_t most) { size_t n = 0; while (n < most && text[n]) n++; return n; }
size_t strlen(const char *text) { return strnlen(text, (size_t)-1); }
char *strcpy(char *to, const char *from) { return memcpy(to, from, strlen(from) + 1); }
char *strncpy(char *to, const char *from, size_t n) {
    size_t length = strnlen(from, n);
    memcpy(to, from, length);
    memset(to + length, 0, n - length);
    return to;
}

/* Memory is only handed out. It all goes back when the program closes, a moment later. */
void *memalign(size_t line, size_t size) {
    static u32 used;
    u32 at = (__ctru_heap + used + line - 1) & ~(u32)(line - 1);
    if (at + size > __ctru_heap + __ctru_heap_size) return NULL;
    used = at + size - __ctru_heap;
    return (void *)at;
}
void *malloc(size_t size) { return memalign(16, size); }
void free(void *old) { (void)old; }

/* Called before and after main() by libctru's start code. */
void initSystem(void (*unused)(void)) {
    (void)unused;
    __sync_init();
    initThreadVars(NULL);
    __system_allocateHeaps();
    for (void (**start)(void) = __init_array_start; start < __init_array_end; start++) (*start)();
    srvInit();
    aptInit();
    hidInit();
    fsInit();
}

void __attribute__((noreturn)) exit(int code) {
    (void)code;
    fsExit();
    hidExit();
    aptExit();
    srvExit();
    svcExitProcess();
}
