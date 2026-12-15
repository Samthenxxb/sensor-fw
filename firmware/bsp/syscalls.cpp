// Minimal C library hooks so printf() goes to USART2 and the linker stops warning
// about unimplemented system calls.
#include <cerrno>
#include <sys/stat.h>
#include "drivers/uart.hpp"

extern "C" {

int _write(int /*fd*/, const char* buf, int len)
{
    for (int i = 0; i < len; ++i) {
        if (buf[i] == '\n') {
            drivers::Uart2::write('\r');
        }
        drivers::Uart2::write(buf[i]);
    }
    return len;
}

int _read(int, char*, int)          { errno = ENOSYS; return -1; }
int _close(int)                     { return -1; }
int _lseek(int, int, int)           { return 0; }
int _isatty(int)                    { return 1; }
int _fstat(int, struct stat* st)    { st->st_mode = S_IFCHR; return 0; }
int _getpid()                       { return 1; }
int _kill(int, int)                 { errno = EINVAL; return -1; }
void _exit(int)                     { while (true) {} }

} // extern "C"
