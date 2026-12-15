# Downloads the FreeRTOS kernel and builds it for the Cortex-M4F (hardware FPU).
include(FetchContent)

FetchContent_Declare(freertos_kernel
  GIT_REPOSITORY https://github.com/FreeRTOS/FreeRTOS-Kernel.git
  GIT_TAG        V11.3.3
  GIT_SHALLOW    TRUE)

# The kernel's CMake looks for a target named freertos_config that provides FreeRTOSConfig.h
add_library(freertos_config INTERFACE)
target_include_directories(freertos_config SYSTEM INTERFACE ${CMAKE_SOURCE_DIR}/firmware/rtos)

set(FREERTOS_PORT "GCC_ARM_CM4F" CACHE STRING "FreeRTOS port" FORCE)
set(FREERTOS_HEAP "4"            CACHE STRING "FreeRTOS heap (heap_4: first-fit with coalescing)" FORCE)

FetchContent_MakeAvailable(freertos_kernel)
