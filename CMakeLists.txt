cmake_minimum_required(VERSION 3.22)
project(sensor_fw C CXX ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)   # lets clangd in VS Code understand the code

if(CMAKE_CROSSCOMPILING)
  # ---------- Firmware for the STM32F407 (runs in Renode) ----------
  include(cmake/cmsis.cmake)
  include(cmake/freertos.cmake)

  set(LINKER_SCRIPT ${CMAKE_SOURCE_DIR}/firmware/bsp/linker/stm32f407vg.ld)

  add_executable(firmware
    firmware/app/main.cpp
    firmware/bsp/clock.cpp
    firmware/bsp/fault.cpp
    firmware/app/log.cpp
    firmware/app/bugs.cpp
    firmware/app/dsp_task.cpp
    firmware/app/health.cpp
    firmware/app/telemetry.cpp
    firmware/app/uart_task.cpp
    firmware/app/sampler_task.cpp
    firmware/bsp/led.cpp
    firmware/bsp/runtime_timer.cpp
    firmware/bsp/syscalls.cpp
    firmware/drivers/lis2dw12.cpp
    firmware/drivers/uart.cpp
    firmware/drivers/uart_tx_irq.cpp
    firmware/comms/packet.cpp
    firmware/rtos/heap.cpp
    firmware/rtos/hooks.cpp)

  target_include_directories(firmware PRIVATE firmware)

  # Deliberate-bug switches for testing the FreeRTOS safety hooks (off by default)
  # Phase 9 debugging lab: build with one deliberate bug (see firmware/app/bugs.hpp)
  set(FW_BUG_CHOICES none stack_overflow leak deadlock priority_inversion priority_inversion_fixed race hardfault)
  set(FW_BUG "none" CACHE STRING "Deliberate bug to build in: ${FW_BUG_CHOICES}")
  set_property(CACHE FW_BUG PROPERTY STRINGS ${FW_BUG_CHOICES})
  if(NOT FW_BUG IN_LIST FW_BUG_CHOICES)
    message(FATAL_ERROR "FW_BUG must be one of: ${FW_BUG_CHOICES}")
  endif()
  if(NOT FW_BUG STREQUAL "none")
    string(TOUPPER "${FW_BUG}" FW_BUG_UPPER)
    target_compile_definitions(firmware PRIVATE FW_BUG_ANY FW_BUG_${FW_BUG_UPPER})
    message(STATUS "Building with deliberate bug: ${FW_BUG}")
  endif()
  # I2C driver: polling (default; verified at 500 Hz in Renode) or interrupt-driven (frees the CPU;
  # meant for real hardware, see firmware/drivers/i2c.hpp for why it isn't the simulation default)
  option(FW_I2C_IRQ "Use the interrupt-driven I2C driver instead of the polling one" OFF)
  if(FW_I2C_IRQ)
    target_sources(firmware PRIVATE firmware/drivers/i2c.cpp)
  else()
    target_sources(firmware PRIVATE firmware/drivers/i2c_polling.cpp)
  endif()
  option(FW_DEMO_CORRUPT_PACKETS "Damage one byte in every 50th data-link packet after its CRC" OFF)
  if(FW_DEMO_CORRUPT_PACKETS)
    target_compile_definitions(firmware PRIVATE FW_DEMO_CORRUPT_PACKETS)
  endif()
  target_link_libraries(firmware PRIVATE cmsis freertos_kernel)
  target_compile_options(firmware PRIVATE -Wall -Wextra)
  # CI builds with -DFW_WERROR=ON so a new warning fails the build (our code only, not FreeRTOS/CMSIS)
  option(FW_WERROR "Treat compiler warnings in the firmware's own code as errors" OFF)
  if(FW_WERROR)
    target_compile_options(firmware PRIVATE -Werror)
  endif()
  target_link_options(firmware PRIVATE
    -T${LINKER_SCRIPT}
    -Wl,-Map=${CMAKE_BINARY_DIR}/firmware.map
    -Wl,--print-memory-usage
    # Route every C allocation (including the C library's own) to the FreeRTOS heap; see rtos/heap.cpp
    -Wl,--wrap=malloc,--wrap=free,--wrap=calloc,--wrap=realloc
    -Wl,--wrap=_malloc_r,--wrap=_free_r,--wrap=_calloc_r,--wrap=_realloc_r)
  set_target_properties(firmware PROPERTIES
    SUFFIX ".elf"
    LINK_DEPENDS ${LINKER_SCRIPT})

  add_custom_command(TARGET firmware POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:firmware> ${CMAKE_BINARY_DIR}/firmware.bin
    COMMENT "Creating firmware.bin")
else()
  # ---------- Unit tests that run on your PC ----------
  enable_testing()
  add_subdirectory(tests/host)
endif()
