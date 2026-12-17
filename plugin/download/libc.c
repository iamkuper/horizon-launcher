// Минимум стандартной библиотеки для mbedTLS внутри системной оболочки: память берется только из
// своего куска, файлов нет, поток один.
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/rng.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

SceClibMspace heapSpace;
unsigned heapUsed, heapPeak, heapFailed;

void *calloc(size_t count, size_t size) {
    if (size && count > 0x7FFFFFFF / size)
        return NULL;
    const size_t bytes = count * size;
    size_t *block = heapSpace ? sceClibMspaceMalloc(heapSpace, bytes + 8) : NULL;
    if (!block) {
        heapFailed++;
        return NULL;
    }
    block[0] = bytes;
    heapUsed += bytes;
    if (heapUsed > heapPeak)
        heapPeak = heapUsed;
    sceClibMemset(block + 2, 0, bytes);
    return block + 2;
}
void free(void *data) {
    if (!data)
        return;
    size_t *block = (size_t *)data - 2;
    heapUsed -= block[0];
    sceClibMspaceFree(heapSpace, block);
}
int vsnprintf(char *to, size_t size, const char *format, va_list args) {
    return sceClibVsnprintf(to, size, format, args);
}
int snprintf(char *to, size_t size, const char *format, ...) {
    va_list args;
    va_start(args, format);
    const int result = sceClibVsnprintf(to, size, format, args);
    va_end(args);
    return result;
}
time_t time(time_t *out) {
    SceKernelTime now = 0;
    sceKernelLibcTime(&now);
    if (out)
        *out = (time_t)now;
    return (time_t)now;
}
int getentropy(void *to, size_t size) {
    return sceKernelGetRandomNumber(to, size) < 0 ? -1 : 0;
}
// mbedTLS вызывается только из одного потока.
int pthread_mutex_init(void *m, const void *a) { (void)m; (void)a; return 0; }
int pthread_mutex_lock(void *m) { (void)m; return 0; }
int pthread_mutex_unlock(void *m) { (void)m; return 0; }
int pthread_mutex_destroy(void *m) { (void)m; return 0; }
static int errnoValue;
int *__errno(void) { return &errnoValue; }
// Самопроверки и работа с файлами: в плагине не вызываются.
int printf(const char *f, ...) { (void)f; return -1; }
int puts(const char *s) { (void)s; return -1; }
int putchar(int c) { (void)c; return -1; }
void *fopen(const char *p, const char *m) { (void)p; (void)m; return NULL; }
int fclose(void *f) { (void)f; return -1; }
size_t fread(void *p, size_t s, size_t n, void *f) { (void)p; (void)s; (void)n; (void)f; return 0; }
size_t fwrite(const void *p, size_t s, size_t n, void *f) { (void)p; (void)s; (void)n; (void)f; return 0; }
int fseek(void *f, long o, int w) { (void)f; (void)o; (void)w; return -1; }
long ftell(void *f) { (void)f; return -1; }
void setbuf(void *f, char *b) { (void)f; (void)b; }
int remove(const char *p) { (void)p; return -1; }
int rename(const char *a, const char *b) { (void)a; (void)b; return -1; }
void *opendir(const char *p) { (void)p; return NULL; }
void *readdir(void *d) { (void)d; return NULL; }
int closedir(void *d) { (void)d; return -1; }
int stat(const char *p, void *s) { (void)p; (void)s; return -1; }
int rand(void) { int v = 0; getentropy(&v, sizeof v); return v & 0x7FFFFFFF; }
int clock_gettime(clockid_t c, struct timespec *t) { (void)c; (void)t; return -1; }
int gettimeofday(void *t, void *z) { (void)t; (void)z; return -1; }
char *fgets(char *s, int n, void *f) { (void)s; (void)n; (void)f; return NULL; }
int inet_pton(int f, const char *s, void *d) { (void)f; (void)s; (void)d; return 0; }
