# The following five lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.22)

# 应用层(页面/框架/组件)放在项目根目录 App/, 作为独立组件参与构建
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/App")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
set(PROJECT_VER "1.0.0")
project(ESP32P4C6Project)
