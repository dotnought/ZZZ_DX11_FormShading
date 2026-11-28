cmake_minimum_required(VERSION 3.20)
project(ZZZFormShading LANGUAGES CXX)

enable_testing()
add_executable(form_shading_test tests/form_shading_test.cpp)
target_compile_features(form_shading_test PRIVATE cxx_std_17)
target_compile_definitions(form_shading_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(form_shading_test PRIVATE d3d11 d3dcompiler)
add_test(NAME d3d11_form_shading
         COMMAND form_shading_test "${CMAKE_CURRENT_SOURCE_DIR}/mod/ZZZ_FormShading")
add_test(NAME d3d11_closeup_smoothing
         COMMAND form_shading_test "${CMAKE_CURRENT_SOURCE_DIR}/mod/ZZZ_FormShading" smoothing)
