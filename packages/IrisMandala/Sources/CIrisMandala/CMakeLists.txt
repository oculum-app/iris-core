# Mandala core: pure C++17, no OpenCV. Used by the Swift package (IrisMandala), the Android library and desktop tests.
cmake_minimum_required(VERSION 3.18)
if(NOT PROJECT_NAME)
  project(iris_mandala LANGUAGES CXX)
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

add_library(iris_mandala STATIC
  src/analysis.cpp src/scene.cpp src/raster.cpp src/features_json.cpp src/c_api.cpp)
target_include_directories(iris_mandala PUBLIC include PRIVATE src)

if(PROJECT_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  enable_testing()
  add_executable(iris_mandala_tests ../../Tests/cpp/mandala_tests.cpp)
  target_link_libraries(iris_mandala_tests PRIVATE iris_mandala)
  add_test(NAME mandala COMMAND iris_mandala_tests)
  add_executable(iris_mandala_cli ../../Tests/cpp/mandala_cli.cpp)
  target_link_libraries(iris_mandala_cli PRIVATE iris_mandala)
endif()
