cmake_minimum_required(VERSION 3.20)
project(rc_detailer VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)  # static libs are linked into rcd_capi.dll/.so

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
  core/src/log.cpp
  core/src/codes/ec2.cpp
  core/src/codes/bs8666.cpp
  core/src/checks/bar_checks.cpp
  core/src/checks/clash.cpp
  core/src/checks/cover.cpp
  core/src/checks/lap_checks.cpp
  core/src/hosting/export_host.cpp
  core/src/hosting/pour_relations.cpp
  core/src/hosting/pour_builder.cpp
  core/src/hosting/pour_proposal.cpp
  core/src/hosting/pour_hosting.cpp
  core/src/detailing/bar_runs.cpp
  core/src/detailing/clash_resolver.cpp
  core/src/detailing/junctions.cpp
  core/src/detailing/openings.cpp
  core/src/detailing/beam_detailer.cpp
  core/src/detailing/column_detailer.cpp
  core/src/detailing/slab_detailer.cpp
  core/src/detailing/wall_detailer.cpp
  core/src/detailing/zones.cpp
  core/src/detailing/overrides.cpp
  core/src/detailing/vertical_runs.cpp
  core/src/detailing/marking.cpp
  core/src/detailing/pile_cap_detailer.cpp
  core/src/systems/recognition.cpp
  core/src/systems/library.cpp
)
target_include_directories(rcd_core PUBLIC core/include)
rcd_set_warnings(rcd_core)

# --- rcd_io: outputs (BBS, pour cards, SVG). Depends on core only.
add_library(rcd_io
  io/src/schedule.cpp
  io/src/svg_elevation.cpp
  io/src/section_svg.cpp
  io/src/pour_view_svg.cpp
  io/src/presentation.cpp
  io/src/bar_painter.cpp
  io/src/drawing_set.cpp
  io/src/sheet_layout.cpp
  io/src/pdf_writer.cpp
)
target_include_directories(rcd_io PUBLIC io/include)
target_link_libraries(rcd_io PUBLIC rcd_core)
rcd_set_warnings(rcd_io)

# --- third party: nlohmann/json (exchange layer only; core stays dependency-free)
include(FetchContent)
FetchContent_Declare(nlohmann_json
  URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
  URL_HASH SHA256=d6c65aca6b1ed68e7a182f4757257b107ae403032760ed6ef121c9d55e81757d
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(nlohmann_json)

# --- rcd_exchange: JSON model in / results out. The contract with Revit and other hosts.
add_library(rcd_exchange exchange/src/json_io.cpp)
target_include_directories(rcd_exchange PUBLIC exchange/include)
target_link_libraries(rcd_exchange PUBLIC rcd_io PRIVATE nlohmann_json::nlohmann_json)
rcd_set_warnings(rcd_exchange)

# --- rcd_capi: C ABI shared library (rcd_capi.dll) that the C# Revit add-in P/Invokes.
add_library(rcd_capi SHARED capi/src/rcd_capi.cpp)
target_include_directories(rcd_capi PUBLIC capi/include)
target_compile_definitions(rcd_capi PRIVATE RCD_CAPI_BUILD)
target_link_libraries(rcd_capi PRIVATE rcd_exchange rcd_examples)
set_target_properties(rcd_capi PROPERTIES POSITION_INDEPENDENT_CODE ON)
rcd_set_warnings(rcd_capi)

# --- rcd_examples: sample models used by the CLI and tests.
add_library(rcd_examples examples/src/two_storey_column.cpp examples/src/beam_frame.cpp examples/src/wall_slab.cpp)
target_include_directories(rcd_examples PUBLIC examples/include)
target_link_libraries(rcd_examples PUBLIC rcd_core)
rcd_set_warnings(rcd_examples)

# --- rcd_project: SQLite project file (model document + run history). Optional: needs SQLite3
#     (Linux: libsqlite3-dev; Windows: vcpkg install sqlite3). The engine and Revit DLL do not use it.
option(RCD_WITH_PROJECT "Build the SQLite project file module and the 'rcd project' commands" ON)
if(RCD_WITH_PROJECT)
  find_package(SQLite3 REQUIRED)
  add_library(rcd_project project/src/project_file.cpp)
  target_include_directories(rcd_project PUBLIC project/include)
  target_link_libraries(rcd_project PUBLIC rcd_exchange PRIVATE SQLite::SQLite3)
  rcd_set_warnings(rcd_project)
endif()

# --- rcd_occt: Open CASCADE solids behind the Solid queries (Phase 0 spike). Optional, off by
#     default (Linux: libocct-modeling-algorithms-dev). Depends on core only; OCCT stays inside.
option(RCD_WITH_OCCT "Build the Open CASCADE geometry module" OFF)
if(RCD_WITH_OCCT)
  find_package(OpenCASCADE REQUIRED COMPONENTS FoundationClasses ModelingData ModelingAlgorithms)
  add_library(rcd_occt occt/src/shape.cpp)
  target_include_directories(rcd_occt PUBLIC occt/include)
  target_include_directories(rcd_occt SYSTEM PRIVATE ${OpenCASCADE_INCLUDE_DIR})
  target_link_libraries(rcd_occt PUBLIC rcd_core
    PRIVATE TKernel TKMath TKBRep TKG3d TKGeomBase TKGeomAlgo TKTopAlgo TKPrim TKBO TKShHealing)
  rcd_set_warnings(rcd_occt)
endif()

# --- rcd: CLI front end.
add_executable(rcd app/main.cpp app/cli_common.cpp)
target_link_libraries(rcd PRIVATE rcd_exchange rcd_examples)
if(RCD_WITH_PROJECT)
  target_sources(rcd PRIVATE app/project_command.cpp)
  target_link_libraries(rcd PRIVATE rcd_project)
  target_compile_definitions(rcd PRIVATE RCD_WITH_PROJECT)
endif()
if(RCD_WITH_OCCT)
  target_link_libraries(rcd PRIVATE rcd_occt)
  target_compile_definitions(rcd PRIVATE RCD_WITH_OCCT)
endif()
rcd_set_warnings(rcd)

# --- tests
include(CTest)
if(BUILD_TESTING)
  add_executable(rcd_tests
    tests/test_main.cpp
    tests/test_geometry.cpp
    tests/test_codes.cpp
    tests/test_hosting.cpp
    tests/test_pour_proposal.cpp
    tests/test_lap_checks.cpp
    tests/test_column.cpp
    tests/test_exchange.cpp
    tests/test_grouping.cpp
    tests/test_castin_views.cpp
    tests/test_beam.cpp
    tests/test_slab_wall.cpp
    tests/test_junctions.cpp
    tests/test_presentation.cpp
    tests/test_pieces.cpp
    tests/test_obstructions.cpp
    tests/test_zones.cpp
    tests/test_overrides.cpp
    tests/test_sheets.cpp
    tests/test_log.cpp
    tests/test_systems.cpp
  )
  target_include_directories(rcd_tests PRIVATE tests)
  target_link_libraries(rcd_tests PRIVATE rcd_exchange rcd_examples rcd_capi nlohmann_json::nlohmann_json)
  if(RCD_WITH_PROJECT)
    target_sources(rcd_tests PRIVATE tests/test_project.cpp)
    target_link_libraries(rcd_tests PRIVATE rcd_project)
  endif()
  if(RCD_WITH_OCCT)
    target_sources(rcd_tests PRIVATE tests/test_occt.cpp)
    target_link_libraries(rcd_tests PRIVATE rcd_occt)
  endif()
  rcd_set_warnings(rcd_tests)
  add_test(NAME rcd_tests COMMAND rcd_tests)
endif()
