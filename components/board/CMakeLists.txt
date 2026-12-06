# Header-only component holding the per-board pin map.
# The board is chosen in menuconfig: Van Monitor → Target board.
idf_component_register(
    INCLUDE_DIRS "."
    REQUIRES esp_driver_gpio esp_adc
)
