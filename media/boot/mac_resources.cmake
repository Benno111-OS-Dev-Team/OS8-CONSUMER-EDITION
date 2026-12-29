# PROJECT:     LiberNT boot media
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     OS 8 Intel Mac boot picker resource destinations
# COPYRIGHT:   Copyright 2026 LiberNT

set(OS8_MAC_RESOURCE_DIR "${REACTOS_SOURCE_DIR}/media/boot/mac")
set(OS8_MAC_RESOURCES)
if(ARCH MATCHES "^(amd64|i386)$")
    foreach(_resource VolumeIcon.icns disk_label disk_label_2x disk_label.contentDetails)
        list(APPEND OS8_MAC_RESOURCES "${OS8_MAC_RESOURCE_DIR}/${_resource}")
    endforeach()
endif()

function(os8_mac_fatten_args _out)
    set(_args)
    foreach(_resource IN LISTS OS8_MAC_RESOURCES)
        get_filename_component(_name "${_resource}" NAME)
        if(_name STREQUAL "VolumeIcon.icns")
            list(APPEND _args -add "${_resource}" ".${_name}")
        else()
            foreach(_dir IN LISTS ARGN)
                list(APPEND _args -add "${_resource}" "${_dir}/.${_name}")
            endforeach()
        endif()
    endforeach()
    set(${_out} "${_args}" PARENT_SCOPE)
endfunction()
