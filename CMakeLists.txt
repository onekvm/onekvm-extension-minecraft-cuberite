cmake_minimum_required(VERSION 3.16)
project(onekvm_cuberite LANGUAGES C CXX)

set(ONEKVM_EXTENSION_VERSION "0.0.0-dev" CACHE STRING
  "OneKVM extension version written to manifest.json")
set(ONEKVM_EXTENSION_ARCH "unknown" CACHE STRING
  "OneKVM target architecture written to manifest.json")
set(ONEKVM_CUBERITE_SOURCE "" CACHE PATH
  "Cuberite source tree. Empty skips the game server binary (host tests).")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(PkgConfig REQUIRED)
pkg_check_modules(JSON_C REQUIRED IMPORTED_TARGET json-c)

add_executable(onekvm-cuberite src/main.cpp)
target_compile_options(onekvm-cuberite PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(onekvm-cuberite PRIVATE PkgConfig::JSON_C)

set(VERSION "${ONEKVM_EXTENSION_VERSION}")
set(ARCH "${ONEKVM_EXTENSION_ARCH}")
configure_file(manifest.json.in manifest.json @ONLY)

install(TARGETS onekvm-cuberite RUNTIME DESTINATION bin)
install(FILES web/page.js DESTINATION web)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/manifest.json" DESTINATION .)
install(FILES LICENSE NOTICE DESTINATION .)
install(FILES LICENSES/Cuberite-Apache-2.0.txt DESTINATION LICENSES)

if(ONEKVM_CUBERITE_SOURCE)
  if(NOT EXISTS "${ONEKVM_CUBERITE_SOURCE}/CMakeLists.txt")
    message(FATAL_ERROR "ONEKVM_CUBERITE_SOURCE has no CMakeLists.txt: ${ONEKVM_CUBERITE_SOURCE}")
  endif()
  set(BUILD_TOOLS OFF CACHE BOOL "Cuberite extra tools" FORCE)
  set(BUILD_UNSTABLE_TOOLS OFF CACHE BOOL "Cuberite unstable tools" FORCE)
  set(NO_NATIVE_OPTIMIZATION ON CACHE BOOL "Cuberite portable codegen" FORCE)
  set(PRECOMPILE_HEADERS OFF CACHE BOOL "Cuberite PCH" FORCE)
  set(SELF_TEST OFF CACHE BOOL "Cuberite tests" FORCE)
  set(UNITY_BUILDS ON CACHE BOOL "Cuberite unity builds" FORCE)
  set(WHOLE_PROGRAM_OPTIMISATION OFF CACHE BOOL "Cuberite LTO" FORCE)
  set(CMAKE_C_FLAGS_RELEASE "-O1 -DNDEBUG" CACHE STRING "" FORCE)
  set(CMAKE_CXX_FLAGS_RELEASE "-O1 -DNDEBUG" CACHE STRING "" FORCE)
  add_subdirectory("${ONEKVM_CUBERITE_SOURCE}" "${CMAKE_BINARY_DIR}/cuberite"
    EXCLUDE_FROM_ALL)
  install(TARGETS Cuberite RUNTIME DESTINATION server)
  install(FILES
    "${ONEKVM_CUBERITE_SOURCE}/Server/brewing.txt"
    "${ONEKVM_CUBERITE_SOURCE}/Server/crafting.txt"
    "${ONEKVM_CUBERITE_SOURCE}/Server/furnace.txt"
    "${ONEKVM_CUBERITE_SOURCE}/Server/items.ini"
    "${ONEKVM_CUBERITE_SOURCE}/Server/monsters.ini"
    "${ONEKVM_CUBERITE_SOURCE}/Server/favicon.png"
    DESTINATION server)
  install(DIRECTORY "${ONEKVM_CUBERITE_SOURCE}/Server/Prefabs"
    DESTINATION server)
  install(DIRECTORY "${ONEKVM_CUBERITE_SOURCE}/Server/Protocol"
    DESTINATION server)
  install(DIRECTORY "${ONEKVM_CUBERITE_SOURCE}/Server/Plugins/Core"
    DESTINATION server/Plugins)
  install(FILES
    "${ONEKVM_CUBERITE_SOURCE}/Server/Plugins/InfoDump.lua"
    "${ONEKVM_CUBERITE_SOURCE}/Server/Plugins/InfoReg.lua"
    DESTINATION server/Plugins)
endif()

include(CTest)
if(BUILD_TESTING)
  add_test(NAME controller-protocol
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/controller-test.sh
            $<TARGET_FILE:onekvm-cuberite>)
endif()
