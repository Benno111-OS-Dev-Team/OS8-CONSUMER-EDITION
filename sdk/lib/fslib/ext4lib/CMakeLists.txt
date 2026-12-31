add_library(ext4format format.c)
target_include_directories(ext4format PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ext4format lwext4)
add_dependencies(ext4format xdk)
