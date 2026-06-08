cmake_minimum_required(VERSION 3.15...3.30)
project(chatlab LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ---------------------------------------------------------------------------
# nlohmann/json (header-only) via FetchContent. Pinned tag, shallow clone.
# ---------------------------------------------------------------------------
include(FetchContent)
set(JSON_BuildTests OFF CACHE INTERNAL "")
# Use the curated release tarball (~110 KB), not a git clone: CMake clones tags
# with `--no-single-branch`, which fetches every branch tip (~50 MB) and is slow
# in CI and on every clean checkout. The tarball is small, fast and hash-pinned.
FetchContent_Declare(
  nlohmann_json
  URL      https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
  URL_HASH SHA256=d6c65aca6b1ed68e7a182f4757257b107ae403032760ed6ef121c9d55e81757d
)
FetchContent_MakeAvailable(nlohmann_json)

# ---------------------------------------------------------------------------
# chat_core: the shared C++ library. ONE source of truth linked by the two
# executables (later phases) and the Python module, so all three test modes
# exercise the same code. PIC is mandatory to link into the .so.
# ---------------------------------------------------------------------------
find_package(Threads REQUIRED)

add_library(chat_core STATIC
  cpp/src/protocol.cpp
  cpp/src/room.cpp
  cpp/src/session.cpp
  cpp/src/server.cpp
  cpp/src/client.cpp
)
target_include_directories(chat_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/cpp/include)
target_link_libraries(chat_core PUBLIC nlohmann_json::nlohmann_json Threads::Threads)
target_compile_features(chat_core PUBLIC cxx_std_17)
set_property(TARGET chat_core PROPERTY POSITION_INDEPENDENT_CODE ON)

# ---------------------------------------------------------------------------
# Standalone executables (Layer B). Built in both plain and scikit-build trees;
# installed onto the venv PATH only under scikit-build (for Modes 2 & 3).
# ---------------------------------------------------------------------------
add_executable(chat-server cpp/apps/server_main.cpp)
target_link_libraries(chat-server PRIVATE chat_core)

add_executable(chat-client cpp/apps/client_main.cpp)
target_link_libraries(chat-client PRIVATE chat_core)

# ---------------------------------------------------------------------------
# Python extension module via nanobind. Only built under scikit-build-core
# (SKBUILD is defined), so a plain `cmake -S . -B build` still builds just the
# C++ library + ctest with no Python/nanobind dependency.
# ---------------------------------------------------------------------------
if(SKBUILD)
  find_package(Python 3.10 REQUIRED COMPONENTS Interpreter Development.Module)
  find_package(nanobind CONFIG REQUIRED)

  nanobind_add_module(_chat bindings/chat_bind.cpp)
  target_link_libraries(_chat PRIVATE chat_core)

  install(TARGETS _chat LIBRARY DESTINATION chatlab COMPONENT python)
  # Executables land in the venv's bin/ (SKBUILD_SCRIPTS_DIR) so the pytest
  # fixtures can launch them by name for Modes 2 & 3.
  install(TARGETS chat-server chat-client RUNTIME DESTINATION ${SKBUILD_SCRIPTS_DIR}
          COMPONENT apps)
endif()

# ---------------------------------------------------------------------------
# C++ unit tests for the pure layer (ctest). Built for a plain `cmake` build;
# needs no Python, no nanobind, no sockets.
# ---------------------------------------------------------------------------
if(NOT SKBUILD)
  enable_testing()
  add_executable(test_protocol cpp/tests/test_protocol.cpp)
  target_link_libraries(test_protocol PRIVATE chat_core)
  add_test(NAME protocol COMMAND test_protocol)
endif()
