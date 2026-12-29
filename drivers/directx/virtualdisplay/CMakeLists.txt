include(${REACTOS_SOURCE_DIR}/sdk/lib/drivers/softgpu/softgpu.cmake)

remove_definitions(-D_WIN32_WINNT=${REACTOS_TARGET_NT})
remove_definitions(-DWINVER=${REACTOS_TARGET_NT})
add_definitions(-D_WIN32_WINNT=0x0603 -DWINVER=0x0603)
add_definitions(-DNTDDI_VERSION=0x06030000)
remove_definitions(-DDXGKDDI_INTERFACE_VERSION=0x1052)
add_definitions(-DDXGKDDI_INTERFACE_VERSION=0x11007)

foreach(driver viogpu vmsvga)
    spec2def(${driver}.sys ${SOFTGPU_ENGINE_SPEC} ADD_IMPORTLIB)
    add_library(${driver} MODULE
        virtualdisplay.c
        ${driver}.c
        ${driver}.rc
        ${CMAKE_CURRENT_BINARY_DIR}/${driver}.def)
    set_module_type(${driver} kernelmodedriver)
    target_link_libraries(${driver} softgpu_engine displib)
    add_importlibs(${driver} ntoskrnl hal)
    add_cd_file(TARGET ${driver} DESTINATION reactos/system32/drivers FOR all)
    add_driver_inf(${driver} ${driver}.inf)
endforeach()
