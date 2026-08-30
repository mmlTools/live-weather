cmake_minimum_required(VERSION 3.28...3.30)

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/common/bootstrap.cmake" NO_POLICY_SCOPE)

project(${_name} VERSION ${_version} LANGUAGES C CXX)

option(ENABLE_FRONTEND_API "Use obs-frontend-api for UI functionality" ON)
option(ENABLE_QT "Use Qt functionality" ON)

include(compilerconfig)
include(defaults)
include(helpers)

# ---------------------------------------------------------
# Qt MOC/UIC/RCC: enable globally for best reliability
# ---------------------------------------------------------
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

add_library(${CMAKE_PROJECT_NAME} MODULE)

find_package(libobs REQUIRED)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::libobs)

# Theme packages are ZIP archives.  The extractor supports stored and deflated
# entries and uses zlib for the latter.
find_package(ZLIB REQUIRED)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE ZLIB::ZLIB)

if(WIN32)
  # C++/WinRT geolocation APIs used by win_location.cpp.
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE windowsapp)
endif()

# -------------------------------
# libcurl (required by weather_location / weather_dock)
# -------------------------------
# Windows/macOS: keep REQUIRED (known-good in your setup)
# Linux: allow fallback to pkg-config if FindCURL can't resolve vars
if(WIN32 OR APPLE)
  find_package(CURL REQUIRED)

  if(TARGET CURL::libcurl)
    target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE CURL::libcurl)
  else()
    target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CURL_INCLUDE_DIRS})
    target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE ${CURL_LIBRARIES})
  endif()

  # If you're linking curl statically on Windows, this is often needed:
  if(WIN32)
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE CURL_STATICLIB=1)
  endif()
else()
  # Linux / other UNIX: first try FindCURL
  find_package(CURL QUIET)

  if(CURL_FOUND)
    if(TARGET CURL::libcurl)
      target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE CURL::libcurl)
    else()
      target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CURL_INCLUDE_DIRS})
      target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE ${CURL_LIBRARIES})
    endif()
  else()
    # Fallback: pkg-config (often works on CI images where FindCURL fails)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
      pkg_check_modules(PC_CURL QUIET libcurl)
    endif()

    if(PC_CURL_FOUND)
      target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${PC_CURL_INCLUDE_DIRS})
      target_link_directories(${CMAKE_PROJECT_NAME} PRIVATE ${PC_CURL_LIBRARY_DIRS})
      target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE ${PC_CURL_LIBRARIES})
      target_compile_options(${CMAKE_PROJECT_NAME} PRIVATE ${PC_CURL_CFLAGS_OTHER})
    else()
      message(
        FATAL_ERROR
        "Could NOT find libcurl development files.\n"
        "Install libcurl dev package and re-run CMake:\n"
        "  - Ubuntu/Debian: sudo apt-get update && sudo apt-get install -y libcurl4-openssl-dev\n"
        "  - Fedora/RHEL:   sudo dnf install -y libcurl-devel\n"
        "  - Arch:         sudo pacman -Syu --noconfirm curl\n"
      )
    endif()
  endif()
endif()

if(ENABLE_FRONTEND_API)
  find_package(obs-frontend-api REQUIRED)
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::obs-frontend-api)
  target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE ENABLE_FRONTEND_API=1)
endif()

if(ENABLE_QT)
  find_package(Qt6 COMPONENTS Core Gui Widgets QUIET)
  if(Qt6_FOUND)
    target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets)
  else()
    find_package(Qt5 COMPONENTS Core Gui Widgets REQUIRED)
    target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE Qt5::Core Qt5::Gui Qt5::Widgets)
  endif()

  # Keep AppleClang quiet like your template
  target_compile_options(
    ${CMAKE_PROJECT_NAME}
    PRIVATE $<$<C_COMPILER_ID:Clang,AppleClang>:-Wno-quoted-include-in-framework-header -Wno-comma>
  )

  target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE ENABLE_QT=1)
endif()

# -------------------------------
# Sources
# -------------------------------
target_sources(
  ${CMAKE_PROJECT_NAME}
  PRIVATE
    src/plugin.cpp
    src/seed_defaults.cpp
    src/theme_settings.cpp
    src/weather_apply.cpp
    src/weather_config.cpp
    src/weather_dock.cpp
    src/weather_location.cpp
    src/weather_state.cpp
    src/weather_themes.cpp
    src/win_location.cpp
    # headers that contain Q_OBJECT (IMPORTANT for AUTOMOC)
    src/include/theme_settings.hpp
)

target_include_directories(
  ${CMAKE_PROJECT_NAME}
  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/src/include
)

target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE PLUGIN_NAME_STR="${_name}" PLUGIN_VERSION_STR="${_version}")

set_target_properties(${CMAKE_PROJECT_NAME} PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED YES)

# Use the standard obs-cmake helper to apply correct output layout/name
set_target_properties_plugin(${CMAKE_PROJECT_NAME} PROPERTIES
  OUTPUT_NAME ${_name}
)

# ---------------------------------------------------------
# macOS artifact fix: produce .plugin bundle (not .so)
# ---------------------------------------------------------
if(APPLE)
  set_target_properties(
    ${CMAKE_PROJECT_NAME}
    PROPERTIES BUNDLE TRUE PREFIX "" SUFFIX ".plugin"
  )
endif()
