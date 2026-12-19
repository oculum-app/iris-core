cmake_minimum_required(VERSION 3.18)
project(iris_core VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(IRIS_BUILD_CLI "Build the iris_cli desktop test tool" ON)

# The library needs only core + imgproc + photo (all present in the OpenCV iOS and Android SDKs).
find_package(OpenCV REQUIRED COMPONENTS core imgproc photo)

add_library(iris_core STATIC src/iris_core.cpp src/iris_c_api.cpp)
target_include_directories(iris_core PUBLIC include PRIVATE src)
target_link_libraries(iris_core PUBLIC ${OpenCV_LIBS})

if(IRIS_BUILD_CLI)
  find_package(OpenCV REQUIRED COMPONENTS core imgproc photo imgcodecs)
  add_executable(iris_cli cli/iris_cli.cpp)
  target_link_libraries(iris_cli PRIVATE iris_core ${OpenCV_LIBS})
endif()
