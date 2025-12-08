idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    REQUIRES
        esp_rainmaker
        rmaker_app_network
        rmaker_app_insights
        nvs_flash
        esp_wifi
        esp_event
)