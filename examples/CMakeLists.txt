# Build in a separate directory. In the downloaded SDK the parent directory
# is a package prefix. In a source checkout, set CMAKE_PREFIX_PATH to a stage.
cmake_minimum_required(VERSION 3.24)
project(check_a_book LANGUAGES C CXX)

set(sdk_config "${CMAKE_CURRENT_SOURCE_DIR}/../lib/cmake/epublint")
if(IS_DIRECTORY "${sdk_config}")
  # Always exercise the SDK we unpacked, even with another copy installed.
  set(epublint_DIR "${sdk_config}")
  find_package(epublint 1 CONFIG REQUIRED PATHS "${sdk_config}" NO_DEFAULT_PATH)
else()
  find_package(epublint 1 CONFIG REQUIRED)
endif()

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
  add_test(NAME cpp_program COMMAND "${CMAKE_COMMAND}"
    "-DPROGRAM=$<TARGET_FILE:check_cpp>" "-DBOOK=${CMAKE_CURRENT_SOURCE_DIR}/../../sample.epub"
    "-DVERSION=${epublint_VERSION}" -P "${CMAKE_CURRENT_SOURCE_DIR}/check-report.cmake")
endif()
