# Shader compilation: HLSL -> SPIR-V (nether_shaderc, built from tools/),
# HLSL -> DXIL (dxc from the Windows SDK) and, with NETHER_SHADERS_MSL (Apple),
# SPIR-V -> MSL (SPIRV-Cross, in nether_shaderc), embedded into generated C++ headers.
#
#   nether_add_shaders(<target> SOURCES shaders/foo.vert.hlsl shaders/foo.frag.hlsl)
#
# File names must end in .vert.hlsl or .frag.hlsl. Each produces a header
# named <name>_<stage>.h defining nether_shaders::<name>_<stage> (a
# nether::gfx::ShaderCode). See engine/shaders/ for the binding rules.

include(ExternalProject)

# ---- host tools (nether_shaderc, nether_pak) -----------------------------------
set(NETHER_SHADERC "" CACHE FILEPATH "Use this prebuilt nether_shaderc instead of building tools/")
set(NETHER_PAK     "" CACHE FILEPATH "Prebuilt nether_pak (required when NETHER_SHADERC is set)")

if(NETHER_SHADERC)
    set(NETHER_SHADERC_EXE ${NETHER_SHADERC} CACHE INTERNAL "")
    set(NETHER_PAK_EXE ${NETHER_PAK} CACHE INTERNAL "")
    set(NETHER_LUAU_CHECK_EXE "" CACHE INTERNAL "")  # tests skip the type checks
    set(NETHER_SHADERC_TARGET "" CACHE INTERNAL "")
else()
    if(CMAKE_HOST_WIN32)
        set(_host_exe_suffix .exe)
    else()
        set(_host_exe_suffix "")
    endif()
    set(_tools_prefix ${CMAKE_BINARY_DIR}/host-tools)
    set(NETHER_SHADERC_EXE ${_tools_prefix}/install/bin/nether_shaderc${_host_exe_suffix} CACHE INTERNAL "")
    set(NETHER_PAK_EXE ${_tools_prefix}/install/bin/nether_pak${_host_exe_suffix} CACHE INTERNAL "")
    set(NETHER_LUAU_CHECK_EXE ${_tools_prefix}/install/bin/nether_luau_check${_host_exe_suffix} CACHE INTERNAL "")

    # Built for the host with its own configure step: no target toolchain file is
    # passed through, so this keeps working when the engine is cross-compiled.
    ExternalProject_Add(nether_host_tools
        SOURCE_DIR       ${PROJECT_SOURCE_DIR}/tools
        BINARY_DIR       ${_tools_prefix}/build
        INSTALL_DIR      ${_tools_prefix}/install
        CMAKE_ARGS       -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=<INSTALL_DIR>
        BUILD_COMMAND    ${CMAKE_COMMAND} --build <BINARY_DIR> --config Release
        INSTALL_COMMAND  ${CMAKE_COMMAND} --install <BINARY_DIR> --config Release
        BUILD_ALWAYS     ON
        BUILD_BYPRODUCTS ${NETHER_SHADERC_EXE} ${NETHER_PAK_EXE} ${NETHER_LUAU_CHECK_EXE}
        USES_TERMINAL_BUILD ON
    )
    set(NETHER_SHADERC_TARGET nether_host_tools CACHE INTERNAL "")
endif()

# ---- dxc (DXIL for Direct3D 12) ---------------------------------------------
# Uses the dxc that ships with the Windows SDK. Without it, shaders are built
# as SPIR-V only and SDL picks the Vulkan backend.
if(CMAKE_HOST_WIN32 AND NOT NETHER_DXC)
    cmake_host_system_information(RESULT _kits_root
        QUERY WINDOWS_REGISTRY "HKLM/SOFTWARE/Microsoft/Windows Kits/Installed Roots"
        VALUE KitsRoot10)
    if(_kits_root)
        file(GLOB _dxc_candidates "${_kits_root}/bin/10.*/x64/dxc.exe")
        list(SORT _dxc_candidates COMPARE NATURAL ORDER DESCENDING)
        list(GET _dxc_candidates 0 _dxc_latest)
    endif()
endif()
find_program(NETHER_DXC NAMES dxc HINTS ${_dxc_latest} DOC "dxc shader compiler (for DXIL)")
if(_dxc_latest AND NOT NETHER_DXC)
    set(NETHER_DXC ${_dxc_latest} CACHE FILEPATH "dxc shader compiler (for DXIL)" FORCE)
endif()

if(NETHER_DXC)
    message(STATUS "NETHER: DXIL shaders via ${NETHER_DXC}")
    set(NETHER_SHADERS_DXIL 1 CACHE INTERNAL "")
else()
    message(STATUS "NETHER: dxc not found, building SPIR-V shaders only (no D3D12)")
    set(NETHER_SHADERS_DXIL 0 CACHE INTERNAL "")
endif()

function(nether_add_shaders target)
    cmake_parse_arguments(ARG "" "" "SOURCES" ${ARGN})

    set(out_dir ${CMAKE_CURRENT_BINARY_DIR}/nether_shaders)
    file(MAKE_DIRECTORY ${out_dir})

    set(headers "")
    foreach(src IN LISTS ARG_SOURCES)
        get_filename_component(abs ${src} ABSOLUTE)
        get_filename_component(file_name ${src} NAME)
        if(NOT file_name MATCHES "^(.+)\\.(vert|frag)\\.hlsl$")
            message(FATAL_ERROR "nether_add_shaders: '${file_name}' must be named <name>.vert.hlsl or <name>.frag.hlsl")
        endif()
        set(base ${CMAKE_MATCH_1})
        set(stage ${CMAKE_MATCH_2})
        string(MAKE_C_IDENTIFIER "${base}_${stage}" ident)
        set(header ${out_dir}/${ident}.h)

        set(dxil_args "")
        set(dxil_file "")
        if(NETHER_DXC)
            if(stage STREQUAL "vert")
                set(profile vs_6_0)
            else()
                set(profile ps_6_0)
            endif()
            set(dxil_file ${out_dir}/${ident}.dxil)
            add_custom_command(
                OUTPUT  ${dxil_file}
                COMMAND ${NETHER_DXC} -T ${profile} -E main -Wno-ignored-attributes -Fo ${dxil_file} ${abs}
                DEPENDS ${abs}
                COMMENT "dxc ${file_name}"
                VERBATIM)
            set(dxil_args --dxil ${dxil_file})
        endif()

        set(msl_args "")
        if(NETHER_SHADERS_MSL)
            set(msl_args --msl)
        endif()

        add_custom_command(
            OUTPUT  ${header}
            COMMAND ${NETHER_SHADERC_EXE} --stage ${stage} --name ${ident} ${dxil_args} ${msl_args} --out ${header} ${abs}
            DEPENDS ${abs} ${dxil_file} ${NETHER_SHADERC_EXE} ${NETHER_SHADERC_TARGET}
            COMMENT "nether_shaderc ${file_name}"
            VERBATIM)
        list(APPEND headers ${header})
    endforeach()

    # Show the HLSL in IDEs without letting Visual Studio try to compile it with FXC.
    set_source_files_properties(${ARG_SOURCES} PROPERTIES HEADER_FILE_ONLY ON)
    target_sources(${target} PRIVATE ${ARG_SOURCES} ${headers})
    target_include_directories(${target} PRIVATE ${out_dir})
endfunction()
