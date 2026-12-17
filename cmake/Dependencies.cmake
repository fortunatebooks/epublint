include(FetchContent)
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
if(EPUBLINT_SYSTEM_DEPS)
  find_package(EXPAT 2.6 REQUIRED)
  find_package(ZLIB REQUIRED)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(deflate REQUIRED IMPORTED_TARGET libdeflate)
  pkg_check_modules(utf8proc REQUIRED IMPORTED_TARGET libutf8proc)
  set(epublint_dependencies EXPAT::EXPAT ZLIB::ZLIB PkgConfig::deflate PkgConfig::utf8proc)
  return()
endif()

# Limit dependency options to this subdirectory. All four libraries are static.
set(BUILD_SHARED_LIBS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(EXPAT_SHARED_LIBS OFF)
set(EXPAT_BUILD_EXAMPLES OFF)
set(EXPAT_BUILD_TESTS OFF)
set(EXPAT_BUILD_TOOLS OFF)
set(EXPAT_BUILD_PKGCONFIG OFF)
set(EXPAT_BUILD_DOCS OFF)
set(EXPAT_ENABLE_INSTALL OFF)
set(LIBDEFLATE_BUILD_SHARED_LIB OFF)
set(LIBDEFLATE_BUILD_GZIP OFF)
set(LIBDEFLATE_BUILD_TESTS OFF)
set(LIBDEFLATE_COMPRESSION_SUPPORT OFF)
set(LIBDEFLATE_GZIP_SUPPORT ON)
set(LIBDEFLATE_INSTALL OFF)
set(UTF8PROC_INSTALL OFF)
set(ZLIB_INSTALL OFF)
set(ZLIB_BUILD_TESTING OFF)
set(ZLIB_BUILD_SHARED OFF)
FetchContent_Declare(expat
  URL https://github.com/libexpat/libexpat/releases/download/R_2_11_0/expat-2.11.0.tar.xz
  URL_HASH SHA256=61e7614b602201c28a189dafee78f5bceaee192bbde46a930752ff09cf5542fa)
FetchContent_Declare(libdeflate
  URL https://github.com/ebiggers/libdeflate/releases/download/v1.27/libdeflate-1.27.tar.gz
  URL_HASH SHA256=fd87458fadf2cbac51d66762c81f41ed7c7a2bb42047f3c4e6cb74675bae9c72)
FetchContent_Declare(utf8proc
  URL https://github.com/JuliaStrings/utf8proc/releases/download/v2.12.0/utf8proc-2.12.0.tar.gz
  URL_HASH SHA256=a393fbef160835fb315bc3e91ba8d86f7a73a7cec9e6198b6c60b848b498bfeb)
FetchContent_Declare(zlib
  URL https://github.com/madler/zlib/releases/download/v1.4/zlib-1.4.tar.gz
  URL_HASH SHA256=02dd159783677a749c04adbdd02b55b8a2bcc7e054f51b76b549199a916ad584)
FetchContent_MakeAvailable(expat libdeflate utf8proc zlib)
set(epublint_dependencies expat libdeflate_static utf8proc zlibstatic)
