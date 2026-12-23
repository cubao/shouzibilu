cmake_minimum_required(VERSION 3.18)
project(shouzibilu LANGUAGES CXX C ASM)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT UNIX)
  message(FATAL_ERROR "The szvim terminal uses POSIX termios (macOS or Linux).")
endif()

file(GLOB ENGINE_SOURCES CONFIGURE_DEPENDS naive_pinyin/src/*.cc)
add_library(szvim_core STATIC
  ${ENGINE_SOURCES}
  third_party/yyjson/yyjson.c
  editor/editor.cc editor/input.cc editor/punctuation.cc editor/motion.cc editor/command.cc editor/visual.cc editor/repeat.cc)
set_target_properties(szvim_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(szvim_core PUBLIC naive_pinyin/include naive_pinyin/src
  third_party third_party/mio third_party/unordered_dense third_party/yyjson editor terminal)
# GNU as and Clang do not share the same include search path for .incbin.
set_property(SOURCE terminal/resources.S PROPERTY COMPILE_DEFINITIONS
  "SZ_DICT=\"${CMAKE_CURRENT_SOURCE_DIR}/data/naive_pinyin.dict.txt\""
  "SZ_BIGRAM=\"${CMAKE_CURRENT_SOURCE_DIR}/data/naive_pinyin.bigram.bin\""
  "SZ_LAYOUTS=\"${CMAKE_CURRENT_SOURCE_DIR}/data/keyboard-layouts.json\"")
set_property(SOURCE terminal/resources.S PROPERTY OBJECT_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/data/naive_pinyin.dict.txt;${CMAKE_CURRENT_SOURCE_DIR}/data/naive_pinyin.bigram.bin;${CMAKE_CURRENT_SOURCE_DIR}/data/keyboard-layouts.json")

add_executable(szvim terminal/main.cc terminal/native.cc terminal/resources.S
  terminal/directory.cc terminal/document.cc terminal/keyboard.cc
  terminal/layout.cc terminal/screen.cc terminal/terminal.cc)
target_link_libraries(szvim PRIVATE szvim_core)
if(APPLE)
  target_link_libraries(szvim PRIVATE "-framework CoreGraphics")
endif()

if(SKBUILD)
  find_package(Python REQUIRED COMPONENTS Interpreter Development.Module)
  execute_process(COMMAND "${Python_EXECUTABLE}" -m nanobind --cmake_dir
                  OUTPUT_VARIABLE nanobind_DIR OUTPUT_STRIP_TRAILING_WHITESPACE)
  find_package(nanobind CONFIG REQUIRED)
  nanobind_add_module(_core python/bindings.cc)
  target_link_libraries(_core PRIVATE szvim_core)
  install(TARGETS _core LIBRARY DESTINATION shouzibilu)
  install(TARGETS szvim RUNTIME DESTINATION shouzibilu/bin)
else()
  install(TARGETS szvim RUNTIME DESTINATION bin)
  install(FILES LICENSE NOTICE.md DESTINATION share/doc/shouzibilu)
endif()
