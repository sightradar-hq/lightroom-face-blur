cmake_minimum_required(VERSION 3.20)
project(faceblur CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(FACEBLUR_VERSION "1.1.0" CACHE STRING "Version string")

if(MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_compile_options(/utf-8)
endif()

# OpenCV built as static libraries (see scripts/build-opencv.sh / .ps1).
set(OpenCV_STATIC ON)
find_package(OpenCV REQUIRED COMPONENTS core imgproc imgcodecs dnn objdetect)

# Embed the YuNet model (MIT) in the binary so the plug-in ships one file.
set(MODEL_FILE ${CMAKE_CURRENT_SOURCE_DIR}/model/face_detection_yunet_2023mar.onnx)
set(MODEL_HEADER ${CMAKE_CURRENT_BINARY_DIR}/generated/yunet_model.h)
file(READ ${MODEL_FILE} MODEL_HEX HEX)
string(LENGTH "${MODEL_HEX}" MODEL_HEX_LEN)
math(EXPR MODEL_SIZE "${MODEL_HEX_LEN} / 2")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," MODEL_BYTES "${MODEL_HEX}")
file(WRITE ${MODEL_HEADER}
  "#pragma once\n#include <cstddef>\nstatic const unsigned char kYunetModel[] = {${MODEL_BYTES}};\nstatic const size_t kYunetModelSize = ${MODEL_SIZE};\n")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${MODEL_FILE})

add_executable(faceblur src/main.cpp src/faces.cpp src/jpegmeta.cpp src/xmpregions.cpp)
target_include_directories(faceblur PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated ${OpenCV_INCLUDE_DIRS})
target_compile_definitions(faceblur PRIVATE FACEBLUR_VERSION="${FACEBLUR_VERSION}")
target_link_libraries(faceblur PRIVATE ${OpenCV_LIBS})
if(UNIX AND NOT APPLE)
  target_link_options(faceblur PRIVATE -static-libstdc++ -static-libgcc)
endif()
if(APPLE)
  target_link_options(faceblur PRIVATE -dead_strip)
endif()
install(TARGETS faceblur RUNTIME DESTINATION bin)
