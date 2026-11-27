# ZoneMatch - OpenFX colour matching plugin
# Copyright (C) 2026 Dany Tambicannou
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.20)
project(ZoneMatch VERSION 0.0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static C++ runtime: the plugin does not depend on the redistributable
# installed next to the host.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(OFX_SDK "${CMAKE_SOURCE_DIR}/external/openfx")
if(NOT EXISTS "${OFX_SDK}/include/ofxCore.h")
  message(FATAL_ERROR "OpenFX SDK missing: run 'git submodule update --init'")
endif()

if(WIN32)
  set(OFX_ARCH_DIR "Win64")
elseif(APPLE)
  set(OFX_ARCH_DIR "MacOS")
else()
  set(OFX_ARCH_DIR "Linux-x86-64")
endif()

# OpenFX C++ support library (BSD-3-Clause), built from the SDK sources.
file(GLOB OFX_SUPPORT_SOURCES "${OFX_SDK}/Support/Library/*.cpp")
add_library(OfxSupport STATIC ${OFX_SUPPORT_SOURCES})
target_include_directories(OfxSupport PUBLIC
  "${OFX_SDK}/include"
  "${OFX_SDK}/Support/include")
if(MSVC)
  target_compile_definitions(OfxSupport PUBLIC NOMINMAX _CRT_SECURE_NO_WARNINGS)
else()
  set_target_properties(OfxSupport PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()

# The plugin itself: a shared library named ZoneMatch.ofx.
add_library(ZoneMatch SHARED ofx/zonematch_plugin.cpp)
set_target_properties(ZoneMatch PROPERTIES PREFIX "" SUFFIX ".ofx"
  CXX_VISIBILITY_PRESET hidden)
target_link_libraries(ZoneMatch PRIVATE OfxSupport)
if(WIN32)
  target_link_libraries(ZoneMatch PRIVATE opengl32)
  target_compile_options(ZoneMatch PRIVATE /W4 /utf-8)
elseif(APPLE)
  target_link_libraries(ZoneMatch PRIVATE "-framework OpenGL")
else()
  target_link_libraries(ZoneMatch PRIVATE GL)
endif()

# Bundle layout expected by OpenFX hosts:
#   ZoneMatch.ofx.bundle/Contents/<arch>/ZoneMatch.ofx
set(ZM_BUNDLE "${CMAKE_BINARY_DIR}/bundle/ZoneMatch.ofx.bundle")
add_custom_command(TARGET ZoneMatch POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "${ZM_BUNDLE}/Contents/${OFX_ARCH_DIR}"
  COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:ZoneMatch>"
          "${ZM_BUNDLE}/Contents/${OFX_ARCH_DIR}/ZoneMatch.ofx"
  COMMENT "Assembling ZoneMatch.ofx.bundle")
