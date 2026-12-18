# SurgeQ top-level build.
#
# Native (Windows, MSYS2 UCRT64 g++):   cmake --preset native-debug
# WebAssembly (Emscripten):             cmake --preset wasm-release
# See docs/SETUP_WINDOWS.md for the full walkthrough.
cmake_minimum_required(VERSION 3.21)
project(SurgeQ VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)  # lets VS Code find headers

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

include(cmake/Warnings.cmake)
enable_testing()

# MinGW: link the GCC runtime statically so .exe files run outside the MSYS2
# terminal (no missing libstdc++-6.dll on a fresh Windows machine).
if(MINGW)
  add_link_options(-static)
endif()

# ---------------------------------------------------------------- engine core
# Same sources for native and WASM. No STL containers/algorithms, no
# exceptions, no RTTI (enforced by the include audit test below).
add_library(surgeq_core STATIC
  engine/src/hello.cpp
  engine/src/c_api.cpp
  engine/src/sim/scenario.cpp
  engine/src/sim/trace.cpp
  engine/src/sim/simulator.cpp
)
target_include_directories(surgeq_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/engine/include)
surgeq_warnings(surgeq_core)
target_compile_options(surgeq_core PRIVATE -fno-exceptions -fno-rtti)

# ---------------------------------------------------------------- native CLI
add_executable(surgeq_cli native/cli_main.cpp)
target_link_libraries(surgeq_cli PRIVATE surgeq_core)
surgeq_warnings(surgeq_cli)

# ---------------------------------------------------------------- benchmarks
add_executable(surgeq_bench benchmarks/bench_main.cpp)
target_link_libraries(surgeq_bench PRIVATE surgeq_core)
surgeq_warnings(surgeq_bench)

# ---------------------------------------------------------------- tests
# Under Emscripten, CTest runs these through Node automatically
# (the toolchain sets CMAKE_CROSSCOMPILING_EMULATOR), so the same tests prove
# the WASM build too.
function(surgeq_add_test name)
  add_executable(${name} tests/${name}.cpp)
  target_link_libraries(${name} PRIVATE surgeq_core)
  target_compile_definitions(${name} PRIVATE SURGEQ_ENABLE_ASSERTS=1)
  surgeq_warnings(${name})
  if(EMSCRIPTEN)
    target_link_options(${name} PRIVATE -sALLOW_MEMORY_GROWTH=1)
  endif()
  add_test(NAME ${name} COMMAND ${name})
endfunction()

surgeq_add_test(test_indexed_heap)
surgeq_add_test(test_ring_buffer)
surgeq_add_test(test_rng_hash)
surgeq_add_test(test_slab_list)
surgeq_add_test(test_hash_map)
surgeq_add_test(test_window_histogram)
surgeq_add_test(test_sim)
surgeq_add_test(test_c_api)

# Parity gate: the hello hash must equal the committed golden value in every
# build (native Debug, native Release, WASM).
file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/hello_golden.txt SURGEQ_HELLO_GOLDEN LIMIT_COUNT 1)
add_test(NAME hello_parity
         COMMAND surgeq_cli hello --seed 42 --n 50000 --expect ${SURGEQ_HELLO_GOLDEN})

# Simulation parity gate: all presets x all policies at seed 42 must produce
# exactly the committed CSV (trace hash, metrics, result hash) in every build.
foreach(preset dispatch checkout alerts)
  add_test(NAME sim_parity_${preset}
           COMMAND ${CMAKE_COMMAND}
                   "-DCMD=$<TARGET_FILE:surgeq_cli>;run;--preset;${preset};--csv"
                   "-DEMULATOR=${CMAKE_CROSSCOMPILING_EMULATOR}"
                   -DGOLDEN=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/sim_golden_${preset}.csv
                   -P ${CMAKE_CURRENT_SOURCE_DIR}/scripts/compare_output.cmake)
endforeach()

# Engine rule: only audited scalar headers, no STL containers/algorithms.
add_test(NAME engine_include_audit
         COMMAND ${CMAKE_COMMAND} -DENGINE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/engine
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/scripts/audit_engine_includes.cmake)

# ---------------------------------------------------------------- WASM module
if(EMSCRIPTEN)
  add_executable(surgeq_wasm engine/src/wasm_entry.cpp)
  target_link_libraries(surgeq_wasm PRIVATE surgeq_core)
  surgeq_warnings(surgeq_wasm)
  set_target_properties(surgeq_wasm PROPERTIES
    OUTPUT_NAME surgeq
    SUFFIX ".mjs"
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/web)
  target_link_options(surgeq_wasm PRIVATE
    -sMODULARIZE=1
    -sEXPORT_ES6=1
    -sEXPORT_NAME=createSurgeQ
    -sENVIRONMENT=web,worker,node
    -sINITIAL_MEMORY=201326592
    -sALLOW_MEMORY_GROWTH=0
    "-sEXPORTED_FUNCTIONS=_sq_abi_version,_sq_engine_version,_sq_hello_hash,_sq_hello_hash_hex,_sq_scenario_new,_sq_scenario_destroy,_sq_scenario_set,_sq_scenario_get,_sq_scenario_set_name,_sq_scenario_get_name,_sq_scenario_validate,_sq_scenario_expected_arrivals,_sq_last_error_field,_sq_last_error_message,_sq_last_error_index,_sq_run_new,_sq_run_destroy,_sq_run_step_to,_sq_run_now,_sq_run_horizon,_sq_run_trace_size,_sq_run_trace_hash,_sq_run_result_hash,_sq_run_frame,_sq_run_series,_sq_run_job,_sq_alloc,_sq_free,_malloc,_free"
    "-sEXPORTED_RUNTIME_METHODS=UTF8ToString,stringToUTF8,lengthBytesUTF8,HEAPU32,HEAPU8")
  # Copy the tiny browser page and Node script next to the module.
  add_custom_command(TARGET surgeq_wasm POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_CURRENT_SOURCE_DIR}/tools/wasm-hello/index.html
            ${CMAKE_CURRENT_SOURCE_DIR}/tools/wasm-hello/run_hello.mjs
            ${CMAKE_BINARY_DIR}/web/)
  # The WASM module itself, called from JavaScript in Node, must match too.
  add_test(NAME hello_parity_js
           COMMAND ${NODE_JS_EXECUTABLE} ${CMAKE_BINARY_DIR}/web/run_hello.mjs 42 50000 ${SURGEQ_HELLO_GOLDEN})
endif()
