# The virtual implement: the firmware's own VT and control code on a PC with a simulated machine, on the bus of can-tcp-hub.
#   cmake -S pc -B build/pc && cmake --build build/pc --config Release
cmake_minimum_required(VERSION 3.18)
project(KrumpliultetoPC CXX C)
# One exe that starts on a clean Windows, without the Visual C++ runtime installed
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

include(FetchContent)
set(CAN_DRIVER "ProemionCANlink" CACHE STRING "" FORCE)
FetchContent_Declare(AgIsoStack GIT_REPOSITORY https://github.com/Open-Agriculture/AgIsoStack-plus-plus.git GIT_TAG 7518c62)
FetchContent_MakeAvailable(AgIsoStack)
find_package(Threads REQUIRED)

set(REPO ${CMAKE_CURRENT_SOURCE_DIR}/..)
set(IOP ${REPO}/pool/krumpliulteto.iop)
set(POOL ${CMAKE_CURRENT_BINARY_DIR}/pool.cpp)
add_custom_command(OUTPUT ${POOL}
  COMMAND ${CMAKE_COMMAND} -DIN=${IOP} -DOUT=${POOL} -DNAME=KRUMPLI_POOL -P ${CMAKE_CURRENT_SOURCE_DIR}/pool.cmake
  DEPENDS ${IOP} pool.cmake)
# the same version as the firmware
file(STRINGS ${REPO}/firmware/platformio.ini version_line REGEX "KRUMPLI_FW_VERSION=")
string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" version "${version_line}")

add_executable(Krumpliulteto main.cpp ${REPO}/firmware/src/vt_app.cpp ${POOL})
# Test program: a Virtual Terminal without a screen
add_executable(HeadlessVT EXCLUDE_FROM_ALL headless_vt.cpp)
foreach(target Krumpliulteto HeadlessVT)
  target_include_directories(${target} PRIVATE ${REPO}/include ${REPO}/firmware/src)
  target_link_libraries(${target} PRIVATE isobus::Isobus isobus::HardwareIntegration isobus::Utility Threads::Threads)
  target_compile_definitions(${target} PRIVATE KRUMPLI_FW_VERSION="${version}")
  if(MSVC)
    target_compile_options(${target} PRIVATE /utf-8)
    target_compile_definitions(${target} PRIVATE NOMINMAX)
  endif()
endforeach()
