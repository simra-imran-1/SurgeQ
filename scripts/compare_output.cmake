cmake_minimum_required(VERSION 3.21)
# Runs a command (optionally through an emulator such as node for WASM) and
# compares its stdout with a golden file. Used for the simulation parity gate.
#   cmake -DCMD="a;b;c" -DEMULATOR=<node or empty> -DGOLDEN=<file> -P compare_output.cmake
set(full ${EMULATOR} ${CMD})
execute_process(COMMAND ${full} OUTPUT_VARIABLE out RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "command failed (${rc}): ${full}")
endif()
file(READ "${GOLDEN}" want)
string(REPLACE "\r\n" "\n" out "${out}")
string(REPLACE "\r\n" "\n" want "${want}")
if(NOT out STREQUAL want)
  message("---- got ----\n${out}\n---- expected (${GOLDEN}) ----\n${want}")
  message(FATAL_ERROR "output differs from golden file")
endif()
message(STATUS "matches ${GOLDEN}")
