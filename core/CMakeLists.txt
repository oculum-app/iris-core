cmake_minimum_required(VERSION 3.18)
project(iris_core VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(IRIS_BUILD_CLI "Build the iris_cli desktop test tool" ON)

# Target: OpenCV 5.x (core + imgproc + photo + geometry). OpenCV 4.x still works (no geometry module there).
find_package(OpenCV REQUIRED COMPONENTS core)
set(IRIS_OPENCV_MODULES core imgproc photo)
if(OpenCV_VERSION_MAJOR GREATER_EQUAL 5)
  list(APPEND IRIS_OPENCV_MODULES geometry)
else()
  message(WARNING "OpenCV ${OpenCV_VERSION} found; the project targets OpenCV 5.x (4.x is still supported)")
endif()
find_package(OpenCV REQUIRED COMPONENTS ${IRIS_OPENCV_MODULES})
message(STATUS "iris_core: OpenCV ${OpenCV_VERSION}, modules: ${IRIS_OPENCV_MODULES}")

add_subdirectory(mandala)   # pure C++ mandala generator (no OpenCV)

add_library(iris_core STATIC src/iris_core.cpp src/iris_c_api.cpp)
target_include_directories(iris_core PUBLIC include PRIVATE src)
target_link_libraries(iris_core PUBLIC iris_mandala ${OpenCV_LIBS})

if(IRIS_BUILD_CLI)
  find_package(OpenCV REQUIRED COMPONENTS ${IRIS_OPENCV_MODULES} imgcodecs)
  add_executable(iris_cli cli/iris_cli.cpp)
  target_link_libraries(iris_cli PRIVATE iris_core ${OpenCV_LIBS})

  # mandala from a photo (iris found by the core pipeline)
  enable_testing()
  add_executable(iris_mandala_photo_test tests/mandala_photo_test.cpp)
  target_link_libraries(iris_mandala_photo_test PRIVATE iris_core ${OpenCV_LIBS})
  add_test(NAME mandala_photo COMMAND iris_mandala_photo_test)
endif()
