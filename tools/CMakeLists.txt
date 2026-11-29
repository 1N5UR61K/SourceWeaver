add_executable(source_render render_test.cpp)
target_link_libraries(source_render PRIVATE source_core)

# "ctest" runs the offline render test (writes WAVs into the build/tools folder).
add_test(NAME offline_render COMMAND source_render WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
