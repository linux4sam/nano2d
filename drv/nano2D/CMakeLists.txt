add_library(nano2D
    chip.c
    common.c
    linux/nano2D_user_os.c
    nano2D.c
    nano2D_debug.c
    nano2D_user.c
    nano2D_user_buffer.c
    nano2D_user_hardware.c
    nano2D_user_hardware_dec.c
    nano2D_user_hardware_source.c
    nano2D_user_hardware_target.c
    nano2D_user_query.c
    series_common.c
)

set_target_properties(nano2D PROPERTIES VERSION 2.0.41 SOVERSION 2)

set(DRV_DIR ${CMAKE_SOURCE_DIR}/drv)

target_sources(nano2D PUBLIC FILE_SET HEADERS
    BASE_DIRS ${DRV_DIR}/inc
    FILES
    ${DRV_DIR}/inc/nano2D.h
    ${DRV_DIR}/inc/nano2D_base.h
    ${DRV_DIR}/inc/nano2D_enum.h
    ${DRV_DIR}/inc/nano2D_option.h
    ${DRV_DIR}/inc/nano2D_types.h
    ${DRV_DIR}/inc/version.h
)

target_include_directories(nano2D PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/linux
    ${DRV_DIR}/inc
    ${DRV_DIR}/inc/shared
    ${DRV_DIR}/nano2Dkernel
)
target_link_options(nano2D PRIVATE -Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/libNano2D.map)
target_link_libraries(nano2D PRIVATE m)

configure_file(nano2D.pc.in nano2D.pc @ONLY)

install(TARGETS nano2D
    LIBRARY
    FILE_SET HEADERS DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/nano2D
)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/nano2D.pc DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)
