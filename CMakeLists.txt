cmake_minimum_required(VERSION 3.16)

# 时光映射 / TimeMapping
# 双 ESP32-S3 键鼠映射方案：input 板采集，main 板映射并注入手机。
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(TimeMapping VERSION 0.1.0)
