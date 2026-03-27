cmake_minimum_required(VERSION 3.16)
project(dual_cam_cap VERSION 3.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(BUILD_SHARED_LIBS "Build shared libraries" OFF)

find_package(PkgConfig REQUIRED)
find_package(OpenCV REQUIRED COMPONENTS core imgproc imgcodecs highgui)
find_package(nlohmann_json 3.2.0 REQUIRED)

pkg_check_modules(GST REQUIRED
    gstreamer-1.0>=1.16
    gstreamer-app-1.0>=1.16
    gstreamer-video-1.0>=1.16
    glib-2.0>=2.56
)

set(DUALCAM_OPTIONAL_OPENCV_CUDA_LIBS "")
find_library(OPENCV_CUDAARITHM_LIB NAMES opencv_cudaarithm)
find_library(OPENCV_CUDAIMGPROC_LIB NAMES opencv_cudaimgproc)
find_library(OPENCV_CUDAWARPING_LIB NAMES opencv_cudawarping)
if(OPENCV_CUDAARITHM_LIB AND OPENCV_CUDAIMGPROC_LIB AND OPENCV_CUDAWARPING_LIB)
    list(APPEND DUALCAM_OPTIONAL_OPENCV_CUDA_LIBS
        ${OPENCV_CUDAARITHM_LIB}
        ${OPENCV_CUDAIMGPROC_LIB}
        ${OPENCV_CUDAWARPING_LIB})
endif()

add_executable(dual_cam_cap
    src/main.cpp
    src/config.cpp
    src/utils.cpp
    src/camera_worker.cpp
    src/image_saver.cpp
    src/renderer.cpp
    src/dual_camera_app.cpp
)

target_include_directories(dual_cam_cap PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${GST_INCLUDE_DIRS}
    ${OpenCV_INCLUDE_DIRS}
)

target_compile_options(dual_cam_cap PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Wconversion
    -Wshadow
    -Wnon-virtual-dtor
    -Wold-style-cast
    -Woverloaded-virtual
    -Wnull-dereference
    -Wdouble-promotion
    ${GST_CFLAGS_OTHER}
)

if(DUALCAM_OPTIONAL_OPENCV_CUDA_LIBS)
    target_compile_definitions(dual_cam_cap PRIVATE DUALCAM_HAS_OPENCV_CUDA=1)
endif()

target_link_directories(dual_cam_cap PRIVATE ${GST_LIBRARY_DIRS})

target_link_libraries(dual_cam_cap PRIVATE
    ${GST_LIBRARIES}
    ${OpenCV_LIBS}
    ${DUALCAM_OPTIONAL_OPENCV_CUDA_LIBS}
    nlohmann_json::nlohmann_json
    pthread
)

set_target_properties(dual_cam_cap PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
)
