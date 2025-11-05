cmake_minimum_required(VERSION 3.28...3.30)

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/common/bootstrap.cmake" NO_POLICY_SCOPE)

# ---- Defaults for name/version if not provided on the command line ----
if(NOT DEFINED _name)
  set(_name "obs-weather-plugin")
endif()
if(NOT DEFINED _version)
  set(_version "1.0.0")
endif()

project(${_name} VERSION ${_version} LANGUAGES C CXX)

# ---- Options ----
option(ENABLE_FRONTEND_API   "Use obs-frontend-api for UI functionality" ON)
option(ENABLE_QT             "Use Qt functionality (dock + settings dialog)" ON)
option(EMBED_DEFAULT_ASSETS  "Embed default theme/locale into the plugin"  ON)
option(ENABLE_HTTP_SERVER    "Serve themes/output over http://127.0.0.1:<port>" ON)

include(compilerconfig)
include(defaults)
include(helpers)

# ---- Global compiler behavior ----
# Do NOT treat warnings as errors
set(CMAKE_COMPILE_WARNING_AS_ERROR OFF)

if(MSVC)
  add_compile_options(/WX- /utf-8)
endif()

# Windows & macOS: use the by-id dock API (code guards switch behavior on this macro)
if (WIN32 OR APPLE)
  add_compile_definitions(HAVE_OBS_DOCK_BY_ID=1)
endif()

# macOS: relax warnings that are promoted to errors in OBS toolchain
if(APPLE)
  add_compile_options(
    $<$<COMPILE_LANGUAGE:C,CXX>:-Wno-error=newline-eof>
    $<$<COMPILE_LANGUAGE:C,CXX>:-Wno-error=deprecated-this-capture>
    $<$<COMPILE_LANGUAGE:C,CXX>:-Wno-error=deprecated-declarations>
  )
endif()

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ---------- Target ----------
add_library(${CMAKE_PROJECT_NAME} MODULE)

if(APPLE OR UNIX)
  set_target_properties(${CMAKE_PROJECT_NAME} PROPERTIES PREFIX "")
endif()

target_include_directories(${CMAKE_PROJECT_NAME}
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# ---------- libobs ----------
find_package(libobs REQUIRED)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::libobs)

# ---------- obs-frontend-api ----------
if(ENABLE_FRONTEND_API)
  find_package(obs-frontend-api REQUIRED)
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::obs-frontend-api)
  target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE ENABLE_FRONTEND_API=1)
endif()

# ---------- libcurl (for HTTPS lookups) ----------
# Try CONFIG mode first (vcpkg/packaged), then module mode.
find_package(CURL QUIET CONFIG)
if(NOT CURL_FOUND)
  find_package(CURL REQUIRED)
endif()
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE CURL::libcurl)

# ---------- Qt (Widgets-only; no QtNetwork needed) ----------
set(QT_PREFIX "")
if(ENABLE_QT)
  # Prefer Qt6; if not found, try Qt5
  find_package(Qt6 COMPONENTS Core Widgets QUIET)
  if(Qt6_FOUND)
    set(QT_PREFIX Qt6)
  else()
    find_package(Qt5 COMPONENTS Core Widgets REQUIRED)
    set(QT_PREFIX Qt5)
  endif()

  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE
    ${QT_PREFIX}::Core
    ${QT_PREFIX}::Widgets
  )

  set_target_properties(${CMAKE_PROJECT_NAME} PROPERTIES AUTOMOC ON AUTOUIC ON AUTORCC ON)
  target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE ENABLE_QT=1)
endif()

# ---------- Embedded HTTP server (cpp-httplib single header) ----------
if(ENABLE_HTTP_SERVER)
  target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE ENABLE_HTTP_SERVER=1)
  target_include_directories(${CMAKE_PROJECT_NAME}
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party  # where httplib.h lives
  )
  # IMPORTANT: do NOT define CPPHTTPLIB_OPENSSL_SUPPORT here
  if(WIN32)
    target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE ws2_32)
  endif()
endif()

# ---------- Sources ----------
set(OBS_WEATHER_CORE_SRC
  src/plugin.cpp
  src/weather_state.cpp
  src/weather_config.cpp
  src/weather_url.cpp
  src/weather_apply.cpp
  src/weather_themes.cpp
  src/seed_defaults.cpp

  # Auto-location helper
  src/weather_location.cpp
)

if(WIN32)
  # Windows precise location (WinRT)
  list(APPEND OBS_WEATHER_CORE_SRC
    src/win_location.cpp
  )
endif()

if(ENABLE_HTTP_SERVER)
  list(APPEND OBS_WEATHER_CORE_SRC
    src/server.cpp
  )
endif()

if(ENABLE_QT)
  list(APPEND OBS_WEATHER_CORE_SRC
    src/weather_settings_dialog.cpp
    src/weather_dock.cpp
  )
  list(APPEND OBS_WEATHER_CORE_SRC
    include/weather_settings_dialog.hpp
    include/weather_location.hpp
  )
endif()

target_sources(${CMAKE_PROJECT_NAME} PRIVATE ${OBS_WEATHER_CORE_SRC})

# Macros used in code
target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
  PLUGIN_NAME_STR="${_name}"
  PLUGIN_VERSION_STR="${_version}"
)

# Windows-specific defs/linkage for WinRT Geolocation
if(WIN32)
  target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE windowsapp)
endif()

# C++ standard
set_target_properties(${CMAKE_PROJECT_NAME} PROPERTIES
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED YES
  CXX_EXTENSIONS NO
  OUTPUT_NAME ${_name}
)

# ============================================================
# EMBED DEFAULT ASSETS INTO THE DLL (text files)
# Generates: generated/embedded_assets.hpp
# ============================================================
if(EMBED_DEFAULT_ASSETS)
  set(_embed_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")
  file(MAKE_DIRECTORY "${_embed_dir}")

  # Files to embed (ADD/REMOVE here)
  set(EMBED_TEXT_FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/data/themes/default/index.html"
    "${CMAKE_CURRENT_SOURCE_DIR}/data/themes/default/style.css"
    "${CMAKE_CURRENT_SOURCE_DIR}/data/themes/default/script.js"
    "${CMAKE_CURRENT_SOURCE_DIR}/data/themes/default/manifest.ini"
    "${CMAKE_CURRENT_SOURCE_DIR}/data/locale/en-US.ini"
    "${CMAKE_CURRENT_SOURCE_DIR}/data/locale/ro-RO.ini"
  )

  set(_asset_entries "")
  foreach(_f IN LISTS EMBED_TEXT_FILES)
    if(EXISTS "${_f}")
      get_filename_component(_fname "${_f}" NAME)
      string(REPLACE "." "_" _fname_id "${_fname}")
      string(REPLACE "-" "_" _fname_id "${_fname_id}")
      string(REPLACE " " "_" _fname_id "${_fname_id}")
      file(READ "${_f}" _contents)
      # Ensure newline at end for raw string safety on some compilers
      if(NOT _contents MATCHES "\n$")
        set(_contents "${_contents}\n")
      endif()
      # Define a presence macro + inline variable in a namespace
      set(_entry
"#define HAVE_${_fname_id} 1
inline constexpr const char* ${_fname_id} = R\"obsplg(${_contents})obsplg\";\n"
      )
      string(APPEND _asset_entries "${_entry}")
    else()
      message(WARNING "Embedded asset missing: ${_f}")
    endif()
  endforeach()

  set(_embedded_header "${_embed_dir}/embedded_assets.hpp")
  file(WRITE "${_embedded_header}" "/* Auto-generated: do not edit. */\n#pragma once\n\nnamespace obs_weather_embedded {\n${_asset_entries}}\n")
  target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE "${_embed_dir}")
  target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE ENABLE_EMBEDDED_DEFAULTS=1)
endif()

# ============================================================
# INSTALL: ONLY THE DLL — assets are seeded by the DLL at runtime
# ============================================================
if(WIN32)
  install(TARGETS ${CMAKE_PROJECT_NAME}
    RUNTIME DESTINATION "obs-plugins/64bit"
    LIBRARY DESTINATION "obs-plugins/64bit"
  )
elseif(APPLE)
  install(TARGETS ${CMAKE_PROJECT_NAME}
    LIBRARY DESTINATION "obs-plugins"
    RUNTIME DESTINATION "obs-plugins"
    BUNDLE  DESTINATION "obs-plugins"
  )
else()
  install(TARGETS ${CMAKE_PROJECT_NAME}
    LIBRARY DESTINATION "obs-plugins"
    RUNTIME DESTINATION "obs-plugins"
  )
endif()
