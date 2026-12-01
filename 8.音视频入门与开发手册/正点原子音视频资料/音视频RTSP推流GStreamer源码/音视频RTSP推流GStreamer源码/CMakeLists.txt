#@author Deng Zhimao
#@email dengzhimao@alientek.com
#http://www.openedv.com/forum.php

cmake_minimum_required(VERSION 3.8)
message(STATUS "cmake version ${CMAKE_VERSION}")

#请根据各自己的开发板设置相应的路径
#SDK/buildroot/output/alientek_rv1126b/host路径就是工具链路径，或者设置为提供的工具链/opt/atk-dlrv1126b-toolchain

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

# 工具链路径
set(TOOLCHAIN /opt/atk-dlrv1126b-toolchain)
set(CMAKE_C_COMPILER ${TOOLCHAIN}/bin/aarch64-buildroot-linux-gnu-gcc)
set(CMAKE_CXX_COMPILER ${TOOLCHAIN}/bin/aarch64-buildroot-linux-gnu-g++)

# Sysroot
set(CMAKE_SYSROOT ${TOOLCHAIN}/aarch64-buildroot-linux-gnu/sysroot)

# pkg-config环境变量
set(ENV{PKG_CONFIG_SYSROOT_DIR} ${CMAKE_SYSROOT})
set(ENV{PKG_CONFIG_PATH} ${CMAKE_SYSROOT}/usr/lib/pkgconfig)
set(ENV{PKG_CONFIG_LIBDIR} ${CMAKE_SYSROOT}/usr/lib/pkgconfig)
cmake_minimum_required(VERSION 3.8)
project(gst-rtsp-server)

message(STATUS "cmake version ${CMAKE_VERSION}")

# 使用pkg-config查找库
find_package(PkgConfig REQUIRED)
pkg_check_modules(GST REQUIRED
    gstreamer-1.0
    gstreamer-rtsp-server-1.0
)

# 包含目录和编译选项
include_directories(${GST_INCLUDE_DIRS})
add_compile_options(${GST_CFLAGS_OTHER})
add_compile_options(-g -O1 -Wno-write-strings -Wno-return-type)

# 创建可执行文件
add_executable(gst-rtsp-server gst-rtsp-server.c)

# 链接库
target_link_libraries(gst-rtsp-server ${GST_LIBRARIES})

# 清理目标
add_custom_target(distclean
    COMMAND ${CMAKE_COMMAND} -E remove CMakeCache.txt
    COMMAND ${CMAKE_COMMAND} -E remove Makefile
    COMMAND ${CMAKE_COMMAND} -E remove_directory CMakeFiles
    COMMAND ${CMAKE_COMMAND} -E remove cmake_install.cmake
    COMMAND ${CMAKE_COMMAND} -E remove ${PROJECT_NAME}
    COMMENT "Clean all CMake generated files and ${PROJECT_NAME}"
)