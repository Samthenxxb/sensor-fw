# Downloads the CMSIS headers at configure time (needs internet the first time).
#  - CMSIS 6 Core: Cortex-M4 core registers, NVIC, SysTick
#  - ST cmsis-device-f4: STM32F407 register map, startup code, SystemInit
include(FetchContent)

FetchContent_Declare(cmsis_core
  GIT_REPOSITORY https://github.com/ARM-software/CMSIS_6.git
  GIT_TAG        v6.4.0
  GIT_SHALLOW    TRUE)

FetchContent_Declare(cmsis_device_f4
  GIT_REPOSITORY https://github.com/STMicroelectronics/cmsis-device-f4.git
  GIT_TAG        v2.6.9
  GIT_SHALLOW    TRUE)

FetchContent_MakeAvailable(cmsis_core cmsis_device_f4)

add_library(cmsis STATIC
  ${cmsis_device_f4_SOURCE_DIR}/Source/Templates/gcc/startup_stm32f407xx.s
  ${cmsis_device_f4_SOURCE_DIR}/Source/Templates/system_stm32f4xx.c)

target_include_directories(cmsis SYSTEM PUBLIC
  ${cmsis_core_SOURCE_DIR}/CMSIS/Core/Include
  ${cmsis_device_f4_SOURCE_DIR}/Include)

target_compile_definitions(cmsis PUBLIC STM32F407xx HSE_VALUE=8000000U)
