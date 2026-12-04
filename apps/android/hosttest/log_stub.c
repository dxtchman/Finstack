/* Android's log function, for running libfinstack on a desktop JVM. */
#include <stdarg.h>
#include <stdio.h>
int __android_log_print(int prio, const char* tag, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "%d/%s: ", prio, tag);
    int n = vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
    return n;
}
