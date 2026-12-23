cmake_minimum_required(VERSION 3.16)
project(ghost_type VERSION 1.1.0 LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# One .exe with no runtime DLLs beside it.
if(MSVC)
  cmake_policy(SET CMP0091 NEW)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# Dependencies are header-only and pinned by checksum. Copies are kept in
# third_party/, so building works offline; without them they are downloaded.
include(FetchContent)
function(find_archive RESULT FILE_NAME DOWNLOAD_URL)
  if(EXISTS ${CMAKE_SOURCE_DIR}/third_party/${FILE_NAME})
    set(${RESULT} ${CMAKE_SOURCE_DIR}/third_party/${FILE_NAME} PARENT_SCOPE)
  else()
    set(${RESULT} ${DOWNLOAD_URL} PARENT_SCOPE)
  endif()
endfunction()
find_archive(JSON_ARCHIVE json-3.11.3.tar.xz
  https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz)
find_archive(HTTPLIB_ARCHIVE cpp-httplib-0.20.1.tar.gz
  https://github.com/yhirose/cpp-httplib/archive/refs/tags/v0.20.1.tar.gz)
if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()

set(JSON_BuildTests OFF CACHE INTERNAL "")
FetchContent_Declare(nlohmann_json
  URL ${JSON_ARCHIVE}
  URL_HASH SHA256=d6c65aca6b1ed68e7a182f4757257b107ae403032760ed6ef121c9d55e81757d)

set(HTTPLIB_USE_OPENSSL_IF_AVAILABLE OFF CACHE INTERNAL "")
set(HTTPLIB_USE_ZLIB_IF_AVAILABLE OFF CACHE INTERNAL "")
set(HTTPLIB_USE_BROTLI_IF_AVAILABLE OFF CACHE INTERNAL "")
set(HTTPLIB_USE_ZSTD_IF_AVAILABLE OFF CACHE INTERNAL "")
FetchContent_Declare(httplib
  URL ${HTTPLIB_ARCHIVE}
  URL_HASH SHA256=b74b1c2c150be2841eba80192f64d93e9a6711985b3ae8aaa1a9cec4863d1dd9)

FetchContent_MakeAvailable(nlohmann_json httplib)

# The interface in ui/ is compiled into the program.
file(GLOB_RECURSE UI_FILES CONFIGURE_DEPENDS
  ${CMAKE_SOURCE_DIR}/ui/*.html ${CMAKE_SOURCE_DIR}/ui/*.css
  ${CMAKE_SOURCE_DIR}/ui/*.js ${CMAKE_SOURCE_DIR}/ui/*.woff2)
set(ASSETS_CPP ${CMAKE_BINARY_DIR}/generated/assets.cpp)
add_custom_command(
  OUTPUT ${ASSETS_CPP}
  COMMAND ${CMAKE_COMMAND} -DUI_DIR=${CMAKE_SOURCE_DIR}/ui -DOUTPUT=${ASSETS_CPP}
          -P ${CMAKE_SOURCE_DIR}/cmake/embed.cmake
  DEPENDS ${UI_FILES} ${CMAKE_SOURCE_DIR}/cmake/embed.cmake
  COMMENT "Embedding the interface"
  VERBATIM)

add_executable(ghost_type
  src/main.cpp src/notebook.cpp src/session.cpp src/server.cpp src/platform.cpp
  ${ASSETS_CPP})
target_include_directories(ghost_type PRIVATE src)
target_compile_definitions(ghost_type PRIVATE GHOST_TYPE_VERSION="${PROJECT_VERSION}")
target_link_libraries(ghost_type PRIVATE nlohmann_json::nlohmann_json httplib::httplib)

if(WIN32)
  target_compile_definitions(ghost_type PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
  target_link_libraries(ghost_type PRIVATE ws2_32 shell32 comdlg32 ole32 user32)
endif()
if(MSVC)
  target_compile_options(ghost_type PRIVATE /utf-8 /W3 /EHsc /bigobj)
else()
  target_compile_options(ghost_type PRIVATE -Wall -Wextra)
endif()
if(MINGW)
  target_link_options(ghost_type PRIVATE -static)
endif()
