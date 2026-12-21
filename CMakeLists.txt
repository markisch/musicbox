cmake_minimum_required(VERSION 3.16)
project(musicbox LANGUAGES C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

if(MSVC)
  add_compile_options(/W4)
else()
  add_compile_options(-Wall -Wextra -pedantic)
endif()

add_library(net STATIC src/net.c)
target_include_directories(net PUBLIC src)
if(WIN32)
  target_link_libraries(net PUBLIC ws2_32)
endif()

add_library(log STATIC src/log.c)
target_include_directories(log PUBLIC src)

add_library(protocol STATIC src/protocol.c)
target_include_directories(protocol PUBLIC src)

include(CTest)
if(BUILD_TESTING)
  add_executable(test_net tests/test_net.c)
  target_link_libraries(test_net PRIVATE net)
  add_test(NAME net COMMAND test_net)
  set_tests_properties(net PROPERTIES TIMEOUT 30)

  add_executable(test_protocol tests/test_protocol.c)
  target_link_libraries(test_protocol PRIVATE protocol)
  add_test(NAME protocol COMMAND test_protocol)
endif()
