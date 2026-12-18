# AppKit calls the same static target as the CLI. No embedded browser or helper.
set(icon "${CMAKE_CURRENT_BINARY_DIR}/EPUBLint.icns")
add_custom_command(OUTPUT "${icon}"
  COMMAND /bin/sh "${CMAKE_CURRENT_SOURCE_DIR}/icon.sh"
          "${CMAKE_CURRENT_SOURCE_DIR}/Icon.svg" "${CMAKE_CURRENT_BINARY_DIR}"
  DEPENDS icon.sh Icon.svg VERBATIM)
set(resources "${icon}" "${PROJECT_SOURCE_DIR}/web/books.svg"
              "${PROJECT_SOURCE_DIR}/LICENSE" "${PROJECT_SOURCE_DIR}/THIRD_PARTY.md")
set_source_files_properties(${resources} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)

add_library(epublint_interface STATIC Window.mm)
set_target_properties(epublint_interface PROPERTIES OBJCXX_STANDARD 23 OBJCXX_EXTENSIONS OFF)
target_compile_options(epublint_interface PRIVATE -fobjc-arc -Wall -Wextra -Wpedantic)
target_link_libraries(epublint_interface PUBLIC epublint::epublint "-framework AppKit" "-framework UniformTypeIdentifiers")
add_executable(epublint_app MACOSX_BUNDLE Main.mm ${resources})
set_target_properties(epublint_app PROPERTIES OUTPUT_NAME EPUBLint OBJCXX_STANDARD 23
  MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in")
target_compile_options(epublint_app PRIVATE -fobjc-arc -Wall -Wextra)
target_link_libraries(epublint_app PRIVATE epublint_interface)
install(TARGETS epublint_app BUNDLE DESTINATION .)
if(EPUBLINT_BUILD_TESTS)
  add_executable(epublint_app_test Tests.mm)
  set_target_properties(epublint_app_test PROPERTIES OBJCXX_STANDARD 23)
  target_compile_options(epublint_app_test PRIVATE -fobjc-arc -Wall -Wextra)
  target_link_libraries(epublint_app_test PRIVATE epublint_interface)
  add_test(NAME mac_app COMMAND ${Python3_EXECUTABLE} "${PROJECT_SOURCE_DIR}/tests/mac_app.py"
    $<TARGET_FILE:epublint_app_test> "${PROJECT_SOURCE_DIR}/web/books.svg")
endif()
