cmake_minimum_required(VERSION 3.22)

# Test pojedynczego VEML7700 na golym ESP (bez glowicy, muxa i reszty).
# Wciagamy tylko sterownik czujnika, zeby budowalo sie szybko.
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../components/flora_veml7700")
set(COMPONENTS main)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(veml_test)
