# CTest's PASS_REGULAR_EXPRESSION would let a matching report override
# a nonzero exit. Require a clean sample and the expected runtime version.
execute_process(COMMAND "${PROGRAM}" "${BOOK}"
  OUTPUT_VARIABLE report COMMAND_ERROR_IS_FATAL ANY)
string(JSON actual GET "${report}" checker checkerVersion)
if(NOT actual STREQUAL "EPUBLint ${VERSION}")
  message(FATAL_ERROR "Expected EPUBLint ${VERSION}, got ${actual}")
endif()
