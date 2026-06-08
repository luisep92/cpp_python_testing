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
FetchContent_Declare(
  nlohmann_json
  GIT_REPOSITORY https://github.com/nlohmann/json.git
  GIT_TAG        v3.11.3
  GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(nlohmann_json)

# ---------------------------------------------------------------------------
# chat_core: the shared C++ library. ONE source of truth linked by the two
# executables (later phases) and the Python module, so all three test modes
# exercise the same code. PIC is mandatory to link into the .so.
# ---------------------------------------------------------------------------
add_library(chat_core STATIC
  cpp/src/protocol.cpp
  cpp/src/room.cpp
  cpp/src/session.cpp
)
target_include_directories(chat_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/cpp/include)
target_link_libraries(chat_core PUBLIC nlohmann_json::nlohmann_json)
target_compile_features(chat_core PUBLIC cxx_std_17)
set_property(TARGET chat_core PROPERTY POSITION_INDEPENDENT_CODE ON)

# ---------------------------------------------------------------------------
# C++ unit tests for the pure layer (ctest). Built for a plain `cmake` build;
# needs no Python, no nanobind, no sockets.
# ---------------------------------------------------------------------------
enable_testing()
add_executable(test_protocol cpp/tests/test_protocol.cpp)
target_link_libraries(test_protocol PRIVATE chat_core)
add_test(NAME protocol COMMAND test_protocol)
