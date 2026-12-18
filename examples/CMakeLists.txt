# Build in a separate directory. In the downloaded SDK the parent directory
# is a package prefix. In a source checkout, set CMAKE_PREFIX_PATH to a stage.
cmake_minimum_required(VERSION 3.24)
project(check_a_book LANGUAGES C CXX)

find_package(epublint 1 CONFIG REQUIRED HINTS "${CMAKE_CURRENT_SOURCE_DIR}/..")

add_executable(check_c validate.c)
add_executable(check_cpp validate.cpp)
target_compile_features(check_cpp PRIVATE cxx_std_23)
foreach(client IN ITEMS check_c check_cpp)
  target_link_libraries(${client} PRIVATE epublint::epublint_shared)
  if(WIN32)
    add_custom_command(TARGET ${client} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:epublint::epublint_shared>" "$<TARGET_FILE_DIR:${client}>"
      VERBATIM)
  endif()
endforeach()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../sample.epub")
  enable_testing()
  add_test(NAME c_program COMMAND check_c "${CMAKE_CURRENT_SOURCE_DIR}/../../sample.epub")
  add_test(NAME cpp_program COMMAND check_cpp "${CMAKE_CURRENT_SOURCE_DIR}/../../sample.epub")
  set_tests_properties(cpp_program PROPERTIES PASS_REGULAR_EXPRESSION "EPUBLint ${epublint_VERSION}")
endif()
