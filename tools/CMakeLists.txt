add_executable(source_render render_test.cpp)
target_link_libraries(source_render PRIVATE source_core)

add_executable(source_edit_test edit_test.cpp)
target_link_libraries(source_edit_test PRIVATE source_core)
add_test(NAME edit_tools COMMAND source_edit_test)

# "ctest" runs the offline render test (writes WAVs into the build/tools folder).
add_test(NAME offline_render COMMAND source_render WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
