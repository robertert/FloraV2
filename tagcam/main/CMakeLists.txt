idf_component_register(SRCS "main.c" "cam_net.c"
                       INCLUDE_DIRS "."
                       REQUIRES flora_cam_board flora_link flora_msgs
                                flora_camera flora_ground esp_psram
                                esp_timer esp_wifi esp_app_format
                                flora_board flora_store flora_id flora_net flora_wifi
                                flora_mqtt flora_diag flora_ota app_update esp_http_server
                       EMBED_TXTFILES "debug.html")
