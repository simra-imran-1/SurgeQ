# Strict warnings for our own code (g++ and Emscripten's clang accept the same
# flags). No -ffast-math anywhere: results must be bit-identical.
function(surgeq_warnings target)
  target_compile_options(${target} PRIVATE
    -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow
    $<$<BOOL:${SURGEQ_WERROR}>:-Werror>)
endfunction()
