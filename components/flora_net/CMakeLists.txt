idf_component_register(SRCS "flora_net.c"
                       INCLUDE_DIRS "include"
                       REQUIRES flora_wifi
                       PRIV_REQUIRES flora_board flora_id flora_mqtt flora_store)
