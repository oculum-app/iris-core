# Mandala generator: pure C++17, no OpenCV. Part of iris_core; also builds on its own (tests run in CI without OpenCV):
#   cmake -S core/mandala -B build && cmake --build build && ./build/iris_mandala_tests
cmake_minimum_required(VERSION 3.18)
if(NOT PROJECT_NAME)
  project(iris_mandala LANGUAGES CXX)
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

add_library(iris_mandala STATIC analysis.cpp scene.cpp raster.cpp features_json.cpp c_api.cpp)
target_include_directories(iris_mandala PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/../include PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

if(PROJECT_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  enable_testing()
  add_executable(iris_mandala_tests tests/mandala_tests.cpp)
  target_link_libraries(iris_mandala_tests PRIVATE iris_mandala)
  add_test(NAME mandala COMMAND iris_mandala_tests)
  add_executable(iris_mandala_cli tests/mandala_cli.cpp)
  target_link_libraries(iris_mandala_cli PRIVATE iris_mandala)
endif()
