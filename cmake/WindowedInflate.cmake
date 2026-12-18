# The decoder hooks are specific to libdeflate 1.27. Build the augmented translation
# unit privately. The fetched tree and any local source overrides stay untouched.
function(epublint_windowed_inflate)
  get_target_property(root libdeflate_static SOURCE_DIR)
  set(src "${root}/lib/deflate_decompress.c")
  set(template "${root}/lib/decompress_template.h")
  file(SHA256 "${src}" src_sha)
  file(SHA256 "${template}" template_sha)
  if(NOT src_sha STREQUAL "985cefd36fc804766ecabe5b18a9b1b1522e43c3ba38d8c1ce80722fd1c4f193"
     OR NOT template_sha STREQUAL "2ae5eeb28dbfb654aac478529389a77ccd2f0e19792bffdcdd246140a7694151")
    message(STATUS "Unrecognized libdeflate source. Using the standard streaming path.")
    return()
  endif()

  set(dir "${CMAKE_CURRENT_BINARY_DIR}/windowed-deflate")
  # The ARM and x86 headers include the decode template by relative path.
  file(GLOB_RECURSE headers RELATIVE "${root}" "${root}/lib/*.h")
  foreach(header IN LISTS headers ITEMS common_defs.h libdeflate.h)
    if(NOT header STREQUAL "lib/decompress_template.h")
      configure_file("${root}/${header}" "${dir}/${header}" COPYONLY)
    endif()
  endforeach()
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${src}" "${template}")

  file(READ "${src}" decoder)
  # The file reader can refill the input buffer in place. Remove the
  # read-only restrict promise on this private dispatch chain.
  string(REPLACE "const void * restrict in," "const void *in," decoder "${decoder}")
  string(REPLACE "struct libdeflate_decompressor {"
    "#include \"epublint_window.h\"\nstruct libdeflate_decompressor {" decoder "${decoder}")
  string(REPLACE "free_func_t free_func;\n};"
    "free_func_t free_func;\n    struct epublint_window *window;\n};" decoder "${decoder}")
  string(APPEND decoder "\n#include \"epublint_scan.inc\"\n")
  file(CONFIGURE OUTPUT "${dir}/lib/deflate_decompress.c" CONTENT "${decoder}" @ONLY)

  # Re-enter the fast loop with the same bit buffer and decode tables when the
  # workspace fills mid-block. At block boundaries leave room for a stored block.
  file(READ "${template}" body)
  string(REPLACE "const void * restrict in," "const void *in," body "${body}")
  string(REPLACE "const u8 * const in_end =" "const u8 *in_end =" body "${body}")
  string(REPLACE "const u8 * const in_fastloop_end =" "const u8 *in_fastloop_end =" body "${body}")
  # A stored block needs up to 65,535 bytes plus header and lookahead.
  string(REPLACE "next_block:\n\t/* Starting to read the next block */" "next_block:
    if (d->window && d->window->source && d->window->source->unread && in_end - in_next < 65552) {
        if (!epublint_refill(d->window, &in_next, &in_end, &in_fastloop_end))
            return LIBDEFLATE_BAD_DATA;
    }" body "${body}")
  set(stop "\t\tu8 *dst;\n\n\t\tREFILL_BITS();")
  string(REPLACE "${stop}" "\t\tu8 *dst;
        if (d->window && d->window->source && d->window->source->unread && in_next >= in_fastloop_end) {
            if (!epublint_refill(d->window, &in_next, &in_end, &in_fastloop_end))
                return LIBDEFLATE_BAD_DATA;
            goto have_decode_tables;
        }
        if (d->window && out_next >= out_fastloop_end) {
            SAFETY_CHECK(overread_count <= ((u8)bitsleft >> 3));
            if (!epublint_slide(d->window, out, &out_next, false))
                return LIBDEFLATE_BAD_DATA;
            goto have_decode_tables;
        }
        REFILL_BITS();" body "${body}")
  string(REPLACE "block_done:\n\t/* Finished decoding a block */" "block_done:
    if (d->window && !is_final_block && (size_t)(out_next - (u8 *)out) >= out_nbytes_avail / 2) {
        SAFETY_CHECK(overread_count <= ((u8)bitsleft >> 3));
        if (!epublint_slide(d->window, out, &out_next, false))
            return LIBDEFLATE_BAD_DATA;
    }" body "${body}")
  # The include must be inside the do/while, before consuming the first
  # lookup. Only the pinned source above has the expected table layout.
  set(consume "\t\t/*\n\t\t * Consume the bits for the litlen decode table entry.")
  string(REPLACE "${consume}" "#include \"epublint_literals.inc\"\n${consume}" body "${body}")
  file(CONFIGURE OUTPUT "${dir}/lib/decompress_template.h" CONTENT "${body}" @ONLY)

  set_source_files_properties("${src}" TARGET_DIRECTORY libdeflate_static PROPERTIES HEADER_FILE_ONLY ON)
  target_sources(libdeflate_static PRIVATE "${dir}/lib/deflate_decompress.c")
  target_include_directories(libdeflate_static PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
  target_compile_definitions(epublint_core PRIVATE EPUBLINT_WINDOWED_INFLATE)
  set(epublint_has_window ON PARENT_SCOPE)
endfunction()
