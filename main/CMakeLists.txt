idf_component_register(
    SRCS "main.c" "console.c" "din_midi.c" "ble_central.c"
    INCLUDE_DIRS "."
    REQUIRES console midi_core bt nvs_flash esp_driver_uart esp_timer
)
