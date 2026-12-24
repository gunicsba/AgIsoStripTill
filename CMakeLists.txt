cmake_minimum_required(VERSION 3.18)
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
# What every implement does on the bus. SOURCE_SUBDIR has no CMakeLists.txt, so its template and tests are not built
FetchContent_Declare(
  AgIsoImplementBase
  GIT_REPOSITORY https://github.com/gunicsba/AgIsoImplementBase.git
  GIT_TAG 47e87c5
  SOURCE_SUBDIR include)
FetchContent_MakeAvailable(AgIsoImplementBase)
find_package(Threads REQUIRED)

file(GLOB BASE_SOURCES ${agisoimplementbase_SOURCE_DIR}/src/*.cpp)
add_library(ImplementBase STATIC ${BASE_SOURCES})
target_include_directories(ImplementBase PUBLIC ${agisoimplementbase_SOURCE_DIR}/include)
target_link_libraries(ImplementBase PUBLIC isobus::Isobus isobus::HardwareIntegration isobus::Utility Threads::Threads)

add_executable(StripTill src/pc/main.cpp src/app/app.cpp src/app/ddop.cpp src/core/control.cpp)
target_include_directories(StripTill PRIVATE include)
target_link_libraries(StripTill PRIVATE ImplementBase)

enable_testing()
add_executable(CoreTests tests/test_core.cpp src/core/control.cpp)
add_test(NAME core COMMAND CoreTests)

# A Virtual Terminal without a screen: loads the pool over the hub, presses keys and prints what changes
add_executable(HeadlessVT EXCLUDE_FROM_ALL tests/headless_vt.cpp)
target_include_directories(HeadlessVT PRIVATE include)
target_link_libraries(HeadlessVT PRIVATE isobus::Isobus isobus::HardwareIntegration isobus::Utility Threads::Threads)
