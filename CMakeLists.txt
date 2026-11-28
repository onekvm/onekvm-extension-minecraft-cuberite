cmake_minimum_required(VERSION 3.16)
project(onekvm_minecraft_cuberite LANGUAGES C)

set(ONEKVM_EXTENSION_VERSION "0.0.0-dev" CACHE STRING
  "OneKVM extension version written to manifest.json")
set(ONEKVM_EXTENSION_ARCH "unknown" CACHE STRING
  "OneKVM target architecture written to manifest.json")
set(ONEKVM_CUBERITE_SOURCE "" CACHE PATH
  "Cuberite source tree. Empty skips the game server binary (host tests).")

find_package(PkgConfig REQUIRED)
pkg_check_modules(JSON_C REQUIRED IMPORTED_TARGET json-c)

add_executable(onekvm-minecraft-cuberite src/main.c src/log.c)
target_compile_options(onekvm-minecraft-cuberite PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(onekvm-minecraft-cuberite PRIVATE PkgConfig::JSON_C)

set(VERSION "${ONEKVM_EXTENSION_VERSION}")
set(ARCH "${ONEKVM_EXTENSION_ARCH}")
configure_file(manifest.json.in manifest.json @ONLY)

install(TARGETS onekvm-minecraft-cuberite RUNTIME DESTINATION bin)
install(FILES web/page.js web/minecraft.svg DESTINATION web)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/manifest.json" DESTINATION .)
install(FILES LICENSE NOTICE DESTINATION .)
install(FILES LICENSES/Cuberite-Apache-2.0.txt DESTINATION LICENSES)

if(ONEKVM_CUBERITE_SOURCE)
  if(NOT EXISTS "${ONEKVM_CUBERITE_SOURCE}/CMakeLists.txt")
    message(FATAL_ERROR "ONEKVM_CUBERITE_SOURCE has no CMakeLists.txt: ${ONEKVM_CUBERITE_SOURCE}")
  endif()
  # Cuberite does add_executable(${CMAKE_PROJECT_NAME}). Nesting it would
  # name the server after this extension project. Keep a separate cmake tree.
  set(_cuberite_bin "${CMAKE_BINARY_DIR}/cuberite/Server/Cuberite")
  set(_cuberite_arch_flags "")
  if(ONEKVM_EXTENSION_ARCH STREQUAL "riscv64")
    # Key generation in bundled mbedTLS stalled with the C906 ISA tuning.
    # Keep Cuberite and its bundled libraries on standard RV64GC instructions.
    set(_cuberite_arch_flags " -march=rv64gc")
  endif()
  set(_cuberite_args
    -S "${ONEKVM_CUBERITE_SOURCE}"
    -B "${CMAKE_BINARY_DIR}/cuberite"
    -DCMAKE_BUILD_TYPE=Release
    -DNO_NATIVE_OPTIMIZATION=ON
    -DWHOLE_PROGRAM_OPTIMISATION=OFF
    -DPRECOMPILE_HEADERS=OFF
    -DUNITY_BUILDS=ON
    -DBUILD_TOOLS=OFF
    -DBUILD_UNSTABLE_TOOLS=OFF
    -DSELF_TEST=OFF
    "-DCMAKE_C_FLAGS=${CMAKE_C_FLAGS}${_cuberite_arch_flags}"
    "-DCMAKE_CXX_FLAGS=${CMAKE_CXX_FLAGS}${_cuberite_arch_flags}"
    "-DCMAKE_EXE_LINKER_FLAGS=${CMAKE_EXE_LINKER_FLAGS} -Wl,-z,stack-size=1048576"
    "-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}"
    "-DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}"
    "-DCMAKE_C_FLAGS_RELEASE=-O1 -DNDEBUG"
    "-DCMAKE_CXX_FLAGS_RELEASE=-O1 -DNDEBUG")
  if(CMAKE_TOOLCHAIN_FILE)
    list(APPEND _cuberite_args "-DCMAKE_TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}")
  endif()
  if(CMAKE_SYSROOT)
    list(APPEND _cuberite_args "-DCMAKE_SYSROOT=${CMAKE_SYSROOT}")
  endif()
  add_custom_command(
    OUTPUT "${_cuberite_bin}"
    COMMAND ${CMAKE_COMMAND} ${_cuberite_args}
    COMMAND ${CMAKE_COMMAND} -E env
            "PATH=${CMAKE_BINARY_DIR}/host-tools:$ENV{PATH}"
            ${CMAKE_COMMAND} --build "${CMAKE_BINARY_DIR}/cuberite"
    DEPENDS "${ONEKVM_CUBERITE_SOURCE}/CMakeLists.txt"
    VERBATIM
    USES_TERMINAL)
  add_custom_target(cuberite-server ALL DEPENDS "${_cuberite_bin}")
  install(PROGRAMS "${_cuberite_bin}" DESTINATION server)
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
            $<TARGET_FILE:onekvm-minecraft-cuberite>)
endif()
