idf_component_register(
  SRCS "main.cpp" "board.cpp" "../../src/app/app.cpp" "../../src/app/ddop.cpp" "../../src/core/control.cpp"
  INCLUDE_DIRS "." "../../include" "../../src"
  REQUIRES agiso_implement agisostack driver nvs_flash esp_timer)
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_17)
