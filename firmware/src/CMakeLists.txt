idf_component_register(
    SRCS "main.cpp" "board_io.cpp" "ota_web.cpp" "planter.cpp" "screen.cpp" "storage.cpp"
    INCLUDE_DIRS "." "../../include"
    REQUIRES esp_wifi esp_event esp_netif nvs_flash esp_http_server app_update driver esp_timer esp_system)
target_add_binary_data(${COMPONENT_TARGET} "../generated/krumpliulteto.iop" BINARY)
