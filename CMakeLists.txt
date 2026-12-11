cmake_minimum_required(VERSION 3.20)
project(LostInTheDark VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

# --- SDL3 (prefer system install, fallback to FetchContent) ---
find_package(SDL3 QUIET)
if(NOT SDL3_FOUND)
    message(STATUS "SDL3 not found on system; fetching SDL3 via FetchContent...")
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_TESTS OFF CACHE BOOL "" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    FetchContent_Declare(
        SDL3
        GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
        GIT_TAG        release-3.2.10
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(SDL3)
endif()

# --- OpenGL ---
find_package(OpenGL REQUIRED)

# --- Wauvio-CPP (prefer sibling/vendored checkout, fallback to FetchContent) ---
set(WAUVIO_DIR "" CACHE PATH "Path to Wauvio-CPP repository root")
if(NOT WAUVIO_DIR)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/Wauvio-CPP/wauvio.hpp")
        set(WAUVIO_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/Wauvio-CPP")
    elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../Wauvio-CPP/wauvio.hpp")
        set(WAUVIO_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Wauvio-CPP")
    endif()
endif()

if(NOT WAUVIO_DIR)
    message(STATUS "Wauvio-CPP not found locally; fetching via FetchContent...")
    FetchContent_Declare(
        wauvio_cpp
        GIT_REPOSITORY https://github.com/artdoesstuff/Wauvio-CPP.git
        GIT_TAG        main
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(wauvio_cpp)
    set(WAUVIO_DIR "${wauvio_cpp_SOURCE_DIR}")
endif()

# --- Prowl-CPP (header-only game AI library; prefer vendored or sibling checkout) ---
set(PROWL_INCLUDE_DIR "" CACHE PATH "Path to Prowl-CPP include directory (containing prowl/prowl.hpp)")
if(NOT PROWL_INCLUDE_DIR)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/prowl/prowl.hpp")
        set(PROWL_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party")
    elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../Prowl-CPP/include/prowl/prowl.hpp")
        set(PROWL_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Prowl-CPP/include")
    endif()
endif()

add_executable(LostInTheDark
    src/main.cpp
)

target_include_directories(LostInTheDark PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${WAUVIO_DIR}"
    "${PROWL_INCLUDE_DIR}"
)

target_link_libraries(LostInTheDark PRIVATE
    SDL3::SDL3
    OpenGL::GL
)

if(MSVC)
    target_compile_definitions(LostInTheDark PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _USE_MATH_DEFINES)
    target_compile_options(LostInTheDark PRIVATE /utf-8)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(LostInTheDark PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()
