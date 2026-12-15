// Sends every dynamic allocation in the firmware to the FreeRTOS heap (heap_4):
//   - C++ new / delete
//   - C malloc / free / calloc, including the C library's own internal calls (_malloc_r ...),
//     which the linker redirects here with --wrap (see CMakeLists.txt)
//
// Why: there is then exactly ONE heap. xPortGetFreeHeapSize() shows every byte in use, so a
// memory leak anywhere shows up as free heap shrinking over time (Phase 9), and running out
// triggers vApplicationMallocFailedHook instead of silent corruption.
#include <cstddef>
#include <cstring>
#include <new>
#include "FreeRTOS.h"
#include "task.h"

// ---------------- C++ ----------------
void* operator new(std::size_t size) { return pvPortMalloc(size); }
void* operator new[](std::size_t size) { return pvPortMalloc(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept { return pvPortMalloc(size); }
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept { return pvPortMalloc(size); }
void operator delete(void* p) noexcept { vPortFree(p); }
void operator delete[](void* p) noexcept { vPortFree(p); }
void operator delete(void* p, std::size_t) noexcept { vPortFree(p); }
void operator delete[](void* p, std::size_t) noexcept { vPortFree(p); }

// ---------------- C (linked with -Wl,--wrap=...) ----------------
struct _reent;

extern "C" {

void* __wrap_malloc(std::size_t size) { return pvPortMalloc(size); }
void __wrap_free(void* p) { vPortFree(p); }

void* __wrap_calloc(std::size_t n, std::size_t size)
{
    void* p = pvPortMalloc(n * size);
    if (p != nullptr) {
        std::memset(p, 0, n * size);
    }
    return p;
}

// heap_4 cannot resize a block in place and doesn't expose block sizes, so realloc is
// deliberately unsupported. If something calls it, the assert tells you exactly what.
void* __wrap_realloc(void* p, std::size_t size)
{
    if (p == nullptr) { return pvPortMalloc(size); }
    if (size == 0) { vPortFree(p); return nullptr; }
    configASSERT(!"realloc is not supported on the FreeRTOS heap");
    return nullptr;
}

// Re-entrant variants used inside newlib (printf's buffers etc.)
void* __wrap__malloc_r(_reent*, std::size_t size) { return __wrap_malloc(size); }
void __wrap__free_r(_reent*, void* p) { __wrap_free(p); }
void* __wrap__calloc_r(_reent*, std::size_t n, std::size_t size) { return __wrap_calloc(n, size); }
void* __wrap__realloc_r(_reent*, void* p, std::size_t size) { return __wrap_realloc(p, size); }

// The C library's own heap is never used now. If anything still reaches it, fail loudly.
void* _sbrk(int)
{
    configASSERT(!"_sbrk called: something bypassed the FreeRTOS heap");
    return reinterpret_cast<void*>(-1);
}

} // extern "C"
