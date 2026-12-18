cmake_minimum_required(VERSION 3.21)
# Fails if any engine source includes a header outside the allowlist or names
# a banned std:: facility. Run by CTest (engine_include_audit) or by hand:
#   cmake -DENGINE_DIR=engine -P scripts/audit_engine_includes.cmake
if(NOT ENGINE_DIR)
  message(FATAL_ERROR "pass -DENGINE_DIR=<path to engine/>")
endif()

set(ALLOWED_SYSTEM cstdint cstddef cstring type_traits limits new stdint.h)
set(BANNED_STD
  vector map set unordered_map unordered_set multimap multiset deque list forward_list
  queue priority_queue stack array string string_view basic_string
  sort stable_sort partial_sort nth_element make_heap push_heap pop_heap sort_heap
  lower_bound upper_bound binary_search min_element max_element
  unique_ptr shared_ptr weak_ptr make_unique make_shared function
  pair tuple optional variant any span bitset swap min max move forward hash)

file(GLOB_RECURSE files "${ENGINE_DIR}/*.hpp" "${ENGINE_DIR}/*.h" "${ENGINE_DIR}/*.cpp")
set(errors 0)
foreach(f IN LISTS files)
  file(STRINGS "${f}" lines)
  set(n 0)
  foreach(line IN LISTS lines)
    math(EXPR n "${n}+1")
    if(line MATCHES "^[ \t]*#[ \t]*include[ \t]*<([^>]+)>")
      set(h "${CMAKE_MATCH_1}")
      if(NOT h IN_LIST ALLOWED_SYSTEM)
        message(SEND_ERROR "${f}:${n}: header <${h}> is not on the engine allowlist")
        math(EXPR errors "${errors}+1")
      endif()
    endif()
    # Strip // comments before looking for std:: names.
    string(REGEX REPLACE "//.*$" "" code "${line}")
    string(REGEX MATCHALL "std::[A-Za-z_]+" uses "${code}")
    foreach(u IN LISTS uses)
      string(REPLACE "std::" "" name "${u}")
      if(name IN_LIST BANNED_STD)
        message(SEND_ERROR "${f}:${n}: std::${name} is banned in the engine")
        math(EXPR errors "${errors}+1")
      endif()
    endforeach()
  endforeach()
endforeach()

list(LENGTH files nfiles)
if(errors GREATER 0)
  message(FATAL_ERROR "engine audit: ${errors} problem(s) in ${nfiles} files")
endif()
message(STATUS "engine audit: ${nfiles} files OK (allowed: ${ALLOWED_SYSTEM})")
