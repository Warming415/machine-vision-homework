# 机器视觉课程 —— 课后作业 3-3：用 gamma 矫正找出暗处的隐藏信息
# 环境：Windows 10/11 + Visual Studio 2022 (MSVC x64) + OpenCV 5.0.0 + CMake 3.16+

cmake_minimum_required(VERSION 3.16)
project(reveal_hidden LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
    add_compile_options(/utf-8)
endif()

if(NOT OpenCV_DIR)
    set(OpenCV_DIR "D:/OpenCV_5.0.0/opencv/build" CACHE PATH "OpenCV build 目录")
endif()
find_package(OpenCV REQUIRED)
message(STATUS "OpenCV 版本: ${OpenCV_VERSION}")

add_executable(reveal_hidden src/main.cpp)
target_include_directories(reveal_hidden PRIVATE ${OpenCV_INCLUDE_DIRS})
target_link_libraries(reveal_hidden PRIVATE ${OpenCV_LIBS})

if(WIN32)
    file(GLOB OpenCV_DLLS
        "${OpenCV_DIR}/x64/vc16/bin/opencv_world*.dll"
        "${OpenCV_DIR}/x64/vc17/bin/opencv_world*.dll"
    )
    if(OpenCV_DLLS)
        add_custom_command(TARGET reveal_hidden POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${OpenCV_DLLS} $<TARGET_FILE_DIR:reveal_hidden>
            COMMENT "复制 OpenCV 运行时 dll")
    endif()
endif()