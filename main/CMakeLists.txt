file(GLOB_RECURSE APP_SOURCES "src/*.c")

idf_component_register(SRCS "PZIR-course-work.c" ${APP_SOURCES}
                    INCLUDE_DIRS "." "include"
                    PRIV_REQUIRES driver esp_timer esp_wifi esp_event esp_netif nvs_flash mqtt json)

