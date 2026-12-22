# Shared build setup. Each folder in targets/ has its own mod.json (one per GD version)
# and a CMakeLists.txt that includes this file. The source code in src/ is shared.

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64")
set(CMAKE_CXX_VISIBILITY_PRESET hidden)

set(MOD_ROOT ${CMAKE_CURRENT_LIST_DIR}/..)

file(GLOB_RECURSE MOD_SOURCES CONFIGURE_DEPENDS ${MOD_ROOT}/src/*.cpp)

add_library(${PROJECT_NAME} SHARED ${MOD_SOURCES})
target_include_directories(${PROJECT_NAME} PRIVATE ${MOD_ROOT}/src)

# The Geode CLI packs about.md, changelog.md and logo.png from the folder that has the mod.json.
# They are kept once, in the repo root, and copied next to each target's mod.json here
# (the copies are git-ignored). Copying again whenever the originals change.
foreach(MOD_DOC about.md changelog.md logo.png)
    configure_file(${MOD_ROOT}/${MOD_DOC} ${CMAKE_CURRENT_SOURCE_DIR}/${MOD_DOC} COPYONLY)
endforeach()

if (NOT DEFINED ENV{GEODE_SDK})
    message(FATAL_ERROR "Unable to find Geode SDK! Please define GEODE_SDK environment variable to point to Geode")
else()
    message(STATUS "Found Geode: $ENV{GEODE_SDK}")
endif()

add_subdirectory($ENV{GEODE_SDK} ${CMAKE_CURRENT_BINARY_DIR}/geode)
target_link_libraries(${PROJECT_NAME} geode-sdk)
