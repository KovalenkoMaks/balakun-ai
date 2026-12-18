idf_component_register(SRCS "main.c" "speaker.c" "voice_client.c" "wifi.c"
                       INCLUDE_DIRS "."
                       EMBED_FILES "test_phrase_24k.pcm"
                       PRIV_REQUIRES esp_driver_gpio esp_driver_i2s esp_event esp_netif esp_timer esp_wifi json nvs_flash)
