cmake_minimum_required(VERSION 3.15)
project(ConsoleMod VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_subdirectory(src/minhook)

add_library(version SHARED
    src/version.cpp
    src/worker.cpp
    src/pump.cpp
    src/event_dispatcher.cpp
    src/event_parser.cpp
    src/il2cpp_api.cpp
    src/handlers.cpp
    src/StreamerConsole/StreamerConsoleConnector.cpp
)

set_target_properties(version PROPERTIES OUTPUT_NAME "version")

target_include_directories(version PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/minhook/include
)

# bcrypt - SHA-256 файла GameAssembly.dll для ключа RVA-таблицы.
target_link_libraries(version PRIVATE minhook bcrypt)

# exports
target_sources(version PRIVATE ${CMAKE_SOURCE_DIR}/src/version.def)

if(MSVC)
    target_compile_options(version PRIVATE /W3 /EHsc)
endif()

# Copy to game dir for dev convenience.
set(GAME_DIR "E:/Games/Legend of Keepers Career of a Dungeon Master" CACHE PATH "Game folder")
add_custom_command(TARGET version POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:version>
        "${GAME_DIR}/version.dll"
    COMMENT "Copying version.dll -> game dir"
)

# RVA-таблица мода читается из той же папки, где лежит GameAssembly.dll.
add_custom_command(TARGET version POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/ConsoleMod_offsets.txt"
        "${GAME_DIR}/ConsoleMod_offsets.txt"
    COMMENT "Copying ConsoleMod_offsets.txt -> game dir"
)