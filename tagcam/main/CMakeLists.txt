idf_component_register(SRCS "main.c"
                       INCLUDE_DIRS "."
                       REQUIRES flora_cam_board flora_link flora_msgs
                                flora_camera flora_ground esp_psram
                                esp_timer esp_driver_gpio esp_driver_uart
                                esp_driver_usb_serial_jtag esp_hw_support)
