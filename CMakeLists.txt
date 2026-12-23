cmake_minimum_required(VERSION 3.16)
project(AgIsoStripTill CXX C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# The PC build talks to the Proemion hub (or to a CANlink) over TCP
set(CAN_DRIVER "ProemionCANlink" CACHE STRING "" FORCE)
include(FetchContent)
FetchContent_Declare(
  AgIsoStack
  GIT_REPOSITORY https://github.com/Open-Agriculture/AgIsoStack-plus-plus.git
  GIT_TAG 7518c62)
FetchContent_MakeAvailable(AgIsoStack)
find_package(Threads REQUIRED)

add_executable(StripTill src/pc/main.cpp src/app/app.cpp src/app/ddop.cpp src/core/control.cpp)
target_include_directories(StripTill PRIVATE include)
target_link_libraries(StripTill PRIVATE isobus::Isobus isobus::HardwareIntegration isobus::Utility Threads::Threads)

enable_testing()
add_executable(CoreTests tests/test_core.cpp src/core/control.cpp)
add_test(NAME core COMMAND CoreTests)

# A Virtual Terminal without a screen: loads the pool over the hub, presses keys and prints what changes
add_executable(HeadlessVT EXCLUDE_FROM_ALL tests/headless_vt.cpp)
target_include_directories(HeadlessVT PRIVATE include)
target_link_libraries(HeadlessVT PRIVATE isobus::Isobus isobus::HardwareIntegration isobus::Utility Threads::Threads)
