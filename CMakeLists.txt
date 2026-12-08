cmake_minimum_required(VERSION 3.20)
project(rc_detailer VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(RCD_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" ON)

function(rcd_set_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /permissive- $<$<BOOL:${RCD_WARNINGS_AS_ERRORS}>:/WX>)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion
      $<$<BOOL:${RCD_WARNINGS_AS_ERRORS}>:-Werror>)
  endif()
endfunction()

# --- rcd_core: geometry, model, codes, hosting, detailing, engine. No I/O, no UI.
add_library(rcd_core
  core/src/geometry.cpp
  core/src/model.cpp
  core/src/engine.cpp
  core/src/codes/ec2.cpp
  core/src/codes/bs8666.cpp
  core/src/hosting/pour_builder.cpp
  core/src/hosting/pour_hosting.cpp
  core/src/detailing/column_detailer.cpp
  core/src/detailing/marking.cpp
)
target_include_directories(rcd_core PUBLIC core/include)
rcd_set_warnings(rcd_core)

# --- rcd_io: outputs (BBS, pour cards, SVG). Depends on core only.
add_library(rcd_io
  io/src/schedule.cpp
  io/src/svg_elevation.cpp
)
target_include_directories(rcd_io PUBLIC io/include)
target_link_libraries(rcd_io PUBLIC rcd_core)
rcd_set_warnings(rcd_io)

# --- rcd_examples: sample models used by the CLI and tests.
add_library(rcd_examples examples/src/two_storey_column.cpp)
target_include_directories(rcd_examples PUBLIC examples/include)
target_link_libraries(rcd_examples PUBLIC rcd_core)
rcd_set_warnings(rcd_examples)

# --- rcd: CLI front end.
add_executable(rcd app/main.cpp)
target_link_libraries(rcd PRIVATE rcd_io rcd_examples)
rcd_set_warnings(rcd)

# --- tests
include(CTest)
if(BUILD_TESTING)
  add_executable(rcd_tests
    tests/test_main.cpp
    tests/test_geometry.cpp
    tests/test_codes.cpp
    tests/test_hosting.cpp
    tests/test_column.cpp
  )
  target_include_directories(rcd_tests PRIVATE tests)
  target_link_libraries(rcd_tests PRIVATE rcd_io rcd_examples)
  rcd_set_warnings(rcd_tests)
  add_test(NAME rcd_tests COMMAND rcd_tests)
endif()
