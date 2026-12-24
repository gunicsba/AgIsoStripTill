# AgIsoImplementBase as an ESP-IDF component. Get the sources once, into upstream/ (see the README):
#   git clone https://github.com/gunicsba/AgIsoImplementBase.git upstream
idf_component_register(
  SRCS "upstream/src/implement_runtime.cpp" "upstream/src/device_description.cpp"
  INCLUDE_DIRS "upstream/include"
  REQUIRES agisostack)
target_compile_features(${COMPONENT_LIB} PUBLIC cxx_std_17)
