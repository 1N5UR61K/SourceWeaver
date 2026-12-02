add_executable(source_render render_test.cpp)
target_link_libraries(source_render PRIVATE source_core)

add_executable(source_edit_test edit_test.cpp)
target_link_libraries(source_edit_test PRIVATE source_core)
add_test(NAME edit_tools COMMAND source_edit_test)

# The tests keep whole engines (16 patterns x 64 x 32 steps) on the stack: give Windows the same 8 MB
# stack that Mac and Linux have by default.
if (WIN32)
  foreach (t source_render source_edit_test)
    if (MSVC)
      target_link_options(${t} PRIVATE /STACK:8388608)
    else()
      target_link_options(${t} PRIVATE -Wl,--stack,8388608)
    endif()
  endforeach()
endif()

# "ctest" runs the offline render test (writes WAVs into the build/tools folder).
add_test(NAME offline_render COMMAND source_render WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
