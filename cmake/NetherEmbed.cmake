# nether_embed_file(<target> FILE <path> SYMBOL <name>)
#
# Generates <name>.h (on <target>'s include path) defining
#   inline constexpr unsigned char <name>[];
#   inline constexpr unsigned long long <name>_size;
# so a file ships inside the executable (e.g. the engine's default font).

set(NETHER_EMBED_SCRIPT ${CMAKE_CURRENT_LIST_DIR}/embed_file.cmake)

function(nether_embed_file target)
    cmake_parse_arguments(ARG "" "FILE;SYMBOL" "" ${ARGN})
    if(NOT ARG_FILE OR NOT ARG_SYMBOL)
        message(FATAL_ERROR "nether_embed_file: FILE and SYMBOL are required")
    endif()
    get_filename_component(input ${ARG_FILE} ABSOLUTE)
    set(out_dir ${CMAKE_CURRENT_BINARY_DIR}/nether_embed)
    set(output ${out_dir}/${ARG_SYMBOL}.h)
    file(MAKE_DIRECTORY ${out_dir})

    add_custom_command(
        OUTPUT  ${output}
        COMMAND ${CMAKE_COMMAND} -DINPUT=${input} -DOUTPUT=${output} -DSYMBOL=${ARG_SYMBOL} -P ${NETHER_EMBED_SCRIPT}
        DEPENDS ${input} ${NETHER_EMBED_SCRIPT}
        COMMENT "Embedding ${ARG_SYMBOL}"
        VERBATIM)
    target_sources(${target} PRIVATE ${output})
    target_include_directories(${target} PRIVATE ${out_dir})
endfunction()
