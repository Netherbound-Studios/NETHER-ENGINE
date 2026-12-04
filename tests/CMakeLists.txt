# Engine tests. Each test is a plain executable that returns 0 on success
# (77 = skipped, e.g. no GPU).
# Run all: ctest --preset vs-debug

function(nova_add_test name)
    add_executable(${name} ${ARGN})
    # Tests may poke engine internals (src/), not only the public API.
    target_include_directories(${name} PRIVATE ${PROJECT_SOURCE_DIR}/engine/src)
    target_link_libraries(${name} PRIVATE nova::engine nova::options)
    target_compile_definitions(${name} PRIVATE NOVA_SHADERS_DXIL=${NOVA_SHADERS_DXIL})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES SKIP_RETURN_CODE 77)
endfunction()

nova_add_test(input_test input_test.cpp)
nova_add_test(render_test render_test.cpp)
target_link_libraries(render_test PRIVATE nova::stb)
