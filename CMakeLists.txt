cmake_minimum_required(VERSION 3.23)

project(
    nano2D
    VERSION 2.0.41
    DESCRIPTION "A graphic library for Vivante GCxxx GPUs"
    LANGUAGES C
)
#set(PROJECT_VERSION_RC 1)
if(DEFINED PROJECT_VERSION_RC)
    string(APPEND PROJECT_VERSION "-rc${PROJECT_VERSION_RC}")
endif()

include(GNUInstallDirs)

set(CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG} -O0 -ggdb")

set(prefix ${CMAKE_INSTALL_PREFIX})
set(exec_prefix \${prefix})
set(libdir \${exec_prefix}/lib)
set(includedir \${prefix}/include)

option(BUILD_SHARED_LIBS "Build using shared libraries" ON)

add_subdirectory(drv/nano2D)
