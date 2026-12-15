idf_component_register(
    SRCS "Clock.cpp"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES board esp_driver_i2c lwip
)
