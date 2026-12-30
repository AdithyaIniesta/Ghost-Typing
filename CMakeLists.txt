cmake_minimum_required(VERSION 3.16)
project(ghost_type VERSION 2.4.0 LANGUAGES CXX)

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

# Each program has its own folder and becomes its own .exe. What they share
# (the typing screen, saving, Windows dialogs) is in common/.
function(add_ghost_program NAME FOLDER)
  # The interface is compiled into the program: common/ui plus <folder>/ui.
  set(UI_FOLDERS ${CMAKE_SOURCE_DIR}/common/ui ${CMAKE_SOURCE_DIR}/${FOLDER}/ui)
  set(UI_FILES "")
  foreach(UI_FOLDER IN LISTS UI_FOLDERS)
    file(GLOB_RECURSE FOUND CONFIGURE_DEPENDS ${UI_FOLDER}/*)
    list(APPEND UI_FILES ${FOUND})
  endforeach()
  set(ASSETS_CPP ${CMAKE_BINARY_DIR}/generated/${NAME}_assets.cpp)
  add_custom_command(
    OUTPUT ${ASSETS_CPP}
    COMMAND ${CMAKE_COMMAND} "-DUI_DIRS=${CMAKE_SOURCE_DIR}/common/ui|${CMAKE_SOURCE_DIR}/${FOLDER}/ui"
            -DOUTPUT=${ASSETS_CPP} -P ${CMAKE_SOURCE_DIR}/cmake/embed.cmake
    DEPENDS ${UI_FILES} ${CMAKE_SOURCE_DIR}/cmake/embed.cmake
    COMMENT "Embedding the interface of ${NAME}"
    VERBATIM)

  file(GLOB SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/${FOLDER}/src/*.cpp)
  add_executable(${NAME} ${SOURCES} ${ASSETS_CPP})
  target_link_libraries(${NAME} PRIVATE ghost_common)
  if(MINGW)
    target_link_options(${NAME} PRIVATE -static)
  endif()
endfunction()

file(GLOB COMMON_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/common/cpp/*.cpp)
add_library(ghost_common STATIC ${COMMON_SOURCES})
target_include_directories(ghost_common PUBLIC common/cpp)
target_compile_definitions(ghost_common PRIVATE GHOST_TYPE_VERSION="${PROJECT_VERSION}")
target_link_libraries(ghost_common PUBLIC nlohmann_json::nlohmann_json httplib::httplib)
if(WIN32)
  target_compile_definitions(ghost_common PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
  target_link_libraries(ghost_common PUBLIC ws2_32 shell32 comdlg32 ole32 uuid user32)
endif()
if(MSVC)
  target_compile_options(ghost_common PUBLIC /utf-8 /W3 /EHsc /bigobj)
else()
  target_compile_options(ghost_common PUBLIC -Wall -Wextra)
endif()

add_ghost_program(ghost_type notebook)
add_ghost_program(ghost_code code)
add_ghost_program(ghost_novel novel)
add_ghost_program(ghost_grab grab)
target_compile_definitions(ghost_grab PRIVATE GHOST_TYPE_VERSION="${PROJECT_VERSION}")
