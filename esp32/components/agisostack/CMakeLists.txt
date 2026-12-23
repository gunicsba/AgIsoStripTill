# AgIsoStack++ as an ESP-IDF component. Get the sources once, into upstream/ (see the README):
#   git clone https://github.com/Open-Agriculture/AgIsoStack-plus-plus.git upstream
idf_component_register(REQUIRES driver esp_timer)
set(CAN_DRIVER "TWAI")
add_subdirectory(upstream agisostack_upstream)
target_link_libraries(${COMPONENT_LIB} INTERFACE Isobus HardwareIntegration Utility)
