cmake_minimum_required(VERSION 3.22)
project(shouzibilu_android LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../../.." ABSOLUTE)
file(GLOB ENGINE_SOURCES CONFIGURE_DEPENDS "${ROOT}/naive_pinyin/src/*.cc")
add_library(shouzibilu SHARED bridge.cc mobile_engine.cc
    ${ENGINE_SOURCES}
    ${ROOT}/third_party/yyjson/yyjson.c
    ${ROOT}/editor/editor.cc ${ROOT}/editor/input.cc ${ROOT}/editor/punctuation.cc
    ${ROOT}/editor/motion.cc ${ROOT}/editor/visual.cc ${ROOT}/editor/command.cc
    ${ROOT}/editor/repeat.cc)
target_include_directories(shouzibilu PRIVATE
    ${ROOT}/naive_pinyin/include ${ROOT}/naive_pinyin/src ${ROOT}/editor
    ${ROOT}/third_party ${ROOT}/third_party/mio ${ROOT}/third_party/yyjson
    ${ROOT}/third_party/unordered_dense)
target_link_libraries(shouzibilu PRIVATE android)
