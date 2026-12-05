cmake_minimum_required(VERSION 3.12)

function(COPY_FROM_TO_DIR src_dir dst_dir)
    file(GLOB src_files ${src_dir}/*)
    foreach(src_file IN LISTS src_files)
        get_filename_component(file_and_ext ${src_file} NAME)
        set(dst_file ${dst_dir}/${file_and_ext})
#        MESSAGE(STATUS "[[[COPY_FROM_TO_DIR]]] :\n   * ${src_file}\n   * ${dst_file}")
#        add_custom_command(COMMAND ${CMAKE_COMMAND} -E make_directory ${dst_dir} OUTPUT ${dst_dir})
        add_custom_command(
            TARGET ${PROJECT_NAME} PRE_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy ${src_file} ${dst_file}
        )
    endforeach()
endfunction()

# Macro to map filters to folder structure for MSVC projects
macro(GroupSources curdir)
    if(MSVC)
		file(GLOB children RELATIVE ${PROJECT_SOURCE_DIR}/${curdir} ${PROJECT_SOURCE_DIR}/${curdir}/*)

        foreach(child ${children})
            if(IS_DIRECTORY ${PROJECT_SOURCE_DIR}/${curdir}/${child})
                GroupSources(${curdir}/${child})
            else()
                string(REPLACE "/" "\\" groupname ${curdir})
                source_group(${groupname} FILES ${PROJECT_SOURCE_DIR}/${curdir}/${child})
            endif()
        endforeach()
    endif()
endmacro()

# Directories
set(DIR_ROOT       ${CMAKE_CURRENT_LIST_DIR})
set(DIR_SOURCES    "${DIR_ROOT}/src")
set(DIR_LIBS       "${DIR_ROOT}/libraries")

set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64")

project (TJE_Framework CXX)

if(MSVC)
  add_definitions(/MP)
endif()

find_package(OpenGL REQUIRED)

if(NOT TARGET OpenGL::GLU)
    message(FATAL_ERROR "GLU could not be found")
endif(NOT TARGET OpenGL::GLU)

set_property(GLOBAL PROPERTY USE_FOLDERS ON)

set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

add_subdirectory(libraries/sdl2 EXCLUDE_FROM_ALL)
add_subdirectory(libraries/glew-cmake EXCLUDE_FROM_ALL)

# Sources
macro(CG_FILES_APPEND)
    file(GLOB FILES_APPEND CONFIGURE_DEPENDS ${ARGV})
    list(APPEND CG_SOURCES ${FILES_APPEND})
endmacro()
macro(CG_SOURCES_APPEND)
    CG_FILES_APPEND(${ARGV0}/*.h)
    CG_FILES_APPEND(${ARGV0}/*.cpp)
endmacro()

CG_SOURCES_APPEND(${DIR_SOURCES})
CG_SOURCES_APPEND(${DIR_SOURCES}/framework)
CG_SOURCES_APPEND(${DIR_SOURCES}/framework/entities)
CG_SOURCES_APPEND(${DIR_SOURCES}/framework/extra)
CG_SOURCES_APPEND(${DIR_SOURCES}/framework/extra/coldet)
CG_SOURCES_APPEND(${DIR_SOURCES}/framework/extra/pathfinder)
CG_SOURCES_APPEND(${DIR_SOURCES}/graphics)
CG_SOURCES_APPEND(${DIR_SOURCES}/game)

add_executable(${PROJECT_NAME} ${CG_SOURCES})

target_include_directories(${PROJECT_NAME} PUBLIC ${DIR_SOURCES})

# Pinned, vendored single-header JSON parser used by the data-driven Arkfall loaders.
add_library(nlohmann_json INTERFACE)
add_library(nlohmann_json::nlohmann_json ALIAS nlohmann_json)
target_include_directories(nlohmann_json INTERFACE
    "${DIR_LIBS}/nlohmann_json/single_include")
target_link_libraries(${PROJECT_NAME} PRIVATE nlohmann_json::nlohmann_json)

set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT ${PROJECT_NAME})

set_property(TARGET ${PROJECT_NAME} PROPERTY VS_DEBUGGER_WORKING_DIRECTORY "${DIR_ROOT}")
# Optional start arguments for the Visual Studio debugger (P05), e.g.
#   cmake -S . -B build -DARKFALL_DEBUG_ARGS="--scenario data/arkfall/dev/production.json"
set(ARKFALL_DEBUG_ARGS "" CACHE STRING "Command line passed to TJE_Framework when started from Visual Studio")
set_property(TARGET ${PROJECT_NAME} PROPERTY VS_DEBUGGER_COMMAND_ARGUMENTS "${ARKFALL_DEBUG_ARGS}")
set_target_properties(${PROJECT_NAME} PROPERTIES 
                      XCODE_GENERATE_SCHEME TRUE
                      XCODE_SCHEME_WORKING_DIRECTORY "${DIR_ROOT}/")

GroupSources(src)

# Ensure that _AMD64_ or _X86_ are defined on Microsoft Windows, as otherwise
# um/winnt.h provided since Windows 10.0.22000 will error.
if (WIN32)
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        add_definitions(-D_AMD64_)
        message(STATUS "64 bits detected")
    elseif(CMAKE_SIZEOF_VOID_P EQUAL 4)
        add_definitions(-D_X86_)
        message(STATUS "32 bits detected")
    endif()
endif()

if (APPLE)
    find_library(cocoa_lib Cocoa REQUIRED)
    target_link_libraries(${PROJECT_NAME} PRIVATE ${cocoa_lib})
endif()

# sdl2
target_link_libraries(${PROJECT_NAME} PRIVATE SDL2)
target_link_libraries(${PROJECT_NAME} PRIVATE SDL2main)
include_directories(${PROJECT_NAME} libraries/sdl2/include)
set_property(TARGET SDL2 PROPERTY FOLDER "External/SDL2")
set_property(TARGET SDL2main PROPERTY FOLDER "External/SDL2")
set_property(TARGET sdl_headers_copy PROPERTY FOLDER "External/SDL2")

# glew
add_definitions(-DGLEW_STATIC)
target_link_libraries(${PROJECT_NAME} PRIVATE libglew_static)
set_property(TARGET libglew_static PROPERTY FOLDER "External/libglew_static")

#opengl
target_link_libraries(${PROJECT_NAME} PRIVATE OpenGL::GL OpenGL::GLU)

# bass
if (WIN32)
    target_link_libraries(${PROJECT_NAME} PUBLIC "${DIR_LIBS}/bass/bass.lib")
elseif (APPLE)
    target_link_libraries(${PROJECT_NAME} PUBLIC "${DIR_LIBS}/bass/libbass.dylib")
else()
    target_link_libraries(${PROJECT_NAME} PUBLIC "${DIR_LIBS}/bass/linux/${CMAKE_SYSTEM_PROCESSOR}/libbass.so")
endif()

# P11: bass.dll next to the executable, so the build output also starts by double click
# (the game finds data/ by itself, see findDataFolder in main.cpp).
if (WIN32)
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${DIR_ROOT}/bass.dll" "$<TARGET_FILE_DIR:${PROJECT_NAME}>")
endif()

# Properties
set_target_properties(${PROJECT_NAME} PROPERTIES CXX_STANDARD 20)
set_target_properties(${PROJECT_NAME} PROPERTIES CXX_STANDARD_REQUIRED ON)

message(STATUS "dir root: ${DIR_ROOT}")
message(STATUS "bin root: ${CMAKE_BINARY_DIR}")

# ---------------------------------------------------------------------------
# Headless Arkfall tests (plan E2). Only sources that need no window or OpenGL
# context are compiled here: JSON loaders, transforms, timing and, from P03 on,
# navigation/simulation. Add each new headless source to ARKFALL_HEADLESS_SOURCES.
#   cmake --build build --config Debug --target arkfall_tests
#   ctest --test-dir build -C Debug --output-on-failure
# ---------------------------------------------------------------------------
enable_testing()

set(ARKFALL_HEADLESS_SOURCES
    ${DIR_SOURCES}/framework/framework.cpp
    ${DIR_SOURCES}/game/json_data.cpp
    ${DIR_SOURCES}/game/asset_catalog.cpp
    ${DIR_SOURCES}/game/scene_parser.cpp
    ${DIR_SOURCES}/game/world_transform.cpp
    ${DIR_SOURCES}/game/surface_height_map.cpp
    ${DIR_SOURCES}/game/terrain_heightfield.cpp
    ${DIR_SOURCES}/game/navigation_grid.cpp
    ${DIR_SOURCES}/game/scenario_loader.cpp
    ${DIR_SOURCES}/game/colonist_catalog.cpp
    ${DIR_SOURCES}/game/colonist_animation.cpp
    ${DIR_SOURCES}/game/rocket_landing.cpp
    ${DIR_SOURCES}/game/building_catalog.cpp
    ${DIR_SOURCES}/game/colony_simulation.cpp
    ${DIR_SOURCES}/game/base_layout.cpp
    ${DIR_SOURCES}/game/strategy_camera.cpp
    ${DIR_SOURCES}/game/picking.cpp
    ${DIR_SOURCES}/game/colony_ui.cpp
    ${DIR_SOURCES}/game/tutorial.cpp
)
file(GLOB ARKFALL_TEST_SOURCES CONFIGURE_DEPENDS ${DIR_ROOT}/tests/*.cpp ${DIR_ROOT}/tests/*.h)

add_executable(arkfall_tests ${ARKFALL_TEST_SOURCES} ${ARKFALL_HEADLESS_SOURCES})
target_include_directories(arkfall_tests PRIVATE ${DIR_SOURCES} ${DIR_ROOT}/tests
    $<TARGET_PROPERTY:SDL2,INTERFACE_INCLUDE_DIRECTORIES>)
add_dependencies(arkfall_tests sdl_headers_copy)
target_link_libraries(arkfall_tests PRIVATE nlohmann_json::nlohmann_json libglew_static OpenGL::GL)
set_target_properties(arkfall_tests PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON FOLDER "Tests"
    VS_DEBUGGER_WORKING_DIRECTORY "${DIR_ROOT}")
if (APPLE)
    target_link_libraries(arkfall_tests PRIVATE ${cocoa_lib})
endif()

# Run from the framework root so the shipped data/arkfall files are validated too.
add_test(NAME arkfall_tests COMMAND arkfall_tests WORKING_DIRECTORY ${DIR_ROOT})

# ---------------------------------------------------------------------------
# P11 headless profiler: simulation cost per tick at 12, 100 and 200 colonists.
#   cmake --build build --config Release --target arkfall_profile
#   (run from TJE_Framework/)  build/Release/arkfall_profile 120
# ---------------------------------------------------------------------------
add_executable(arkfall_profile ${DIR_ROOT}/tools/profile/arkfall_profile.cpp ${ARKFALL_HEADLESS_SOURCES})
target_include_directories(arkfall_profile PRIVATE ${DIR_SOURCES} $<TARGET_PROPERTY:SDL2,INTERFACE_INCLUDE_DIRECTORIES>)
add_dependencies(arkfall_profile sdl_headers_copy)
target_link_libraries(arkfall_profile PRIVATE nlohmann_json::nlohmann_json libglew_static OpenGL::GL)
set_target_properties(arkfall_profile PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON FOLDER "Tests"
    VS_DEBUGGER_WORKING_DIRECTORY "${DIR_ROOT}")
if (APPLE)
    target_link_libraries(arkfall_profile PRIVATE ${cocoa_lib})
endif()

# ---------------------------------------------------------------------------
# P11 Release package (plan P11 item 8): the executable, its runtime DLLs, the game data,
# the licences and the instructions, in one folder that runs anywhere.
#   cmake --build build --config Release --target TJE_Framework
#   cmake --install build --config Release --prefix dist/ARKFALL
# or tools/package_release.ps1, which does both and zips the folder.
# ---------------------------------------------------------------------------
install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION .)
if (WIN32)
    install(FILES "${DIR_ROOT}/bass.dll" "$<TARGET_FILE:SDL2>" DESTINATION .)
    # The Visual C++ runtime, for machines without Visual Studio.
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION .)
    include(InstallRequiredSystemLibraries)
endif()
install(DIRECTORY "${DIR_ROOT}/data/arkfall" "${DIR_ROOT}/data/shaders" "${DIR_ROOT}/data/textures" "${DIR_ROOT}/data/audio"
    DESTINATION data PATTERN "*.mbin" EXCLUDE)
install(FILES "${DIR_ROOT}/PLAY.txt" DESTINATION .)
install(FILES "${DIR_LIBS}/sdl2/LICENSE.txt" DESTINATION licenses RENAME SDL2_LICENSE.txt)
