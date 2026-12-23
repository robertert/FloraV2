idf_component_register(SRCS "flora_id.c"
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES flora_board flora_store nvs_flash)
