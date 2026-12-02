add_library(usermod_esp_can INTERFACE)

target_sources(usermod_esp_can INTERFACE
    ${CMAKE_CURRENT_LIST_DIR}/esp_can.c
)

target_include_directories(usermod_esp_can INTERFACE
    ${CMAKE_CURRENT_LIST_DIR}
)

target_link_libraries(usermod INTERFACE usermod_esp_can)
