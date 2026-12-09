cmake_minimum_required(VERSION 3.20)
project(mcl LANGUAGES C)     #  multinomial_classification

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(FetchContent)
FetchContent_Declare(
    vmbla
    GIT_REPOSITORY https://github.com/nkonondememiguel3-droid/virtual-memory-backed-linear-arena.git
    GIT_TAG main
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(vmbla)

add_library(stb INTERFACE)
target_include_directories(stb INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/external/")

add_library(csv STATIC "${CMAKE_CURRENT_SOURCE_DIR}/external/libcsv/libcsv.c")
target_include_directories(csv PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/external/)

set(SOURCE_FILES main.c loader.c display.c stb_impl.c model.c)
add_executable(${PROJECT_NAME} ${SOURCE_FILES})
target_include_directories(${PROJECT_NAME} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(${PROJECT_NAME} PRIVATE vmbla stb csv )
target_compile_options(${PROJECT_NAME} PRIVATE
    -Wall -Wextra -Wpedantic -O2 -Wshadow -Wconversion -Wsign-conversion -Wdouble-promotion -Wformat=2
)

add_executable(classify classify.c model.c display.c stb_impl.c)
target_include_directories(classify PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(classify PRIVATE vmbla stb csv )
