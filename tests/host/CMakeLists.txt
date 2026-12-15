find_package(GTest REQUIRED)
find_package(Threads REQUIRED)

add_executable(host_tests
  test_ring_buffer.cpp
  test_fakes.cpp
  test_lis2dw12.cpp
  test_biquad.cpp
  test_packet.cpp
  # firmware code compiled for the PC
  ${CMAKE_SOURCE_DIR}/firmware/drivers/lis2dw12.cpp
  ${CMAKE_SOURCE_DIR}/firmware/comms/packet.cpp
  ${CMAKE_SOURCE_DIR}/firmware/app/telemetry.cpp)

# Firmware headers that don't touch hardware or FreeRTOS are compiled straight into the tests
target_include_directories(host_tests PRIVATE
  ${CMAKE_SOURCE_DIR}/firmware
  ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(host_tests PRIVATE -Wall -Wextra -Werror)
target_link_libraries(host_tests PRIVATE GTest::gtest_main Threads::Threads)

include(GoogleTest)
gtest_discover_tests(host_tests)
