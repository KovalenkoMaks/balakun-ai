idf_component_register(SRCS "main.c" "voice_client.c" "wifi.c"
                       INCLUDE_DIRS "."
                       EMBED_FILES "test_phrase_24k.pcm"
                       PRIV_REQUIRES esp_driver_gpio esp_event esp_netif esp_timer esp_wifi json nvs_flash)
