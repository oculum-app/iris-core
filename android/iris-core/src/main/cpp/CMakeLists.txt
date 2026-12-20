# Android: libiris_core.so = shared C++ core + JNI bridge.
cmake_minimum_required(VERSION 3.22.1)
project(iris_android LANGUAGES CXX)

# OpenCV Android SDK: pass -DOpenCV_DIR=<OpenCV-android-sdk>/sdk/native/jni (done by build.gradle.kts)
set(OpenCV_STATIC ON)
set(IRIS_BUILD_CLI OFF CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../../../../core ${CMAKE_BINARY_DIR}/core)

# Mandala generator: pure C++ (no OpenCV), shared with the Swift package IrisMandala.
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../../../../packages/IrisMandala/Sources/CIrisMandala ${CMAKE_BINARY_DIR}/mandala)

add_library(iris_jni SHARED iris_jni.cpp iris_mandala_jni.cpp)
set_target_properties(iris_jni PROPERTIES OUTPUT_NAME iris_core_jni)
target_link_libraries(iris_jni PRIVATE iris_core iris_mandala log)
# keep the .so small: only JNI symbols are exported
target_compile_options(iris_jni PRIVATE -fvisibility=hidden)
target_link_options(iris_jni PRIVATE -Wl,--gc-sections -Wl,--exclude-libs,ALL)
