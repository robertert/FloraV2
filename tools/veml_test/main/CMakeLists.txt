idf_component_register(SRCS "main.c"
                       INCLUDE_DIRS "."
                       REQUIRES flora_veml7700 esp_driver_i2c esp_driver_gpio)
