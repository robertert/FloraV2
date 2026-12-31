idf_component_register(SRCS "main.c" "cam_net.c"
                       INCLUDE_DIRS "."
                       REQUIRES flora_cam_board flora_link flora_msgs
                                flora_camera flora_ground esp_psram
                                esp_timer esp_wifi esp_app_format
                                esp_driver_gpio esp_driver_uart
                                esp_driver_usb_serial_jtag esp_hw_support
                                flora_board flora_store flora_id flora_net flora_wifi
                                flora_mqtt flora_diag flora_ota app_update esp_http_server
                       EMBED_TXTFILES "debug.html")
