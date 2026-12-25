set(BOARD "../out/seeed/dashboard/main")
idf_component_register(
  SRCS "sticky.cpp" "transfer.cpp" "qr/qrcodegen.c" "../src/inbox.cpp" "../src/reader.cpp" "../src/epub.cpp" "../src/illustration.cpp" "../src/history.cpp" "${BOARD}/devices/sticky_power.cpp" "${BOARD}/board/board.cpp"
  INCLUDE_DIRS "../src" "../out" "${BOARD}/devices" "${BOARD}" "${BOARD}/board"
  PRIV_REQUIRES mbedtls bootloader_support esp_wifi esp_http_server esp_event esp_netif nvs_flash esp_psram seeed_epaper gt911 esp_driver_spi esp_driver_gpio esp_driver_i2c esp_timer esp_pm fatfs sdmmc esp_driver_sdspi
  EMBED_FILES "../out/system.xb"
  EMBED_TXTFILES "send.html"
)

if(XABC_TEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE XABC_TEST=1)
endif()
