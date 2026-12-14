cmake_minimum_required(VERSION 3.21)

project(kode-docker VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Qt6 6.12 REQUIRED COMPONENTS Core Qml Quick Test)
qt_standard_project_setup(REQUIRES 6.12)

# Kode's SDK: KodeSdk_DIR its release's lib/cmake/KodeSdk (tools/fetch-sdk.sh),
# or a Kode build's sdk/.
find_package(KodeSdk 1.19 REQUIRED)

# What the tests reach without Kode.
add_library(docker_core STATIC src/DockerCommands.h src/DockerCommands.cpp)
target_include_directories(docker_core PUBLIC src)
target_link_libraries(docker_core PUBLIC Qt6::Core)
set_target_properties(docker_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Laid out in build/plugin as Kode loads it (kode --plugin-folder build/plugin);
# package-plugin makes its zip.
kode_add_plugin(kodeplugin_docker
    MANIFEST kode-plugin.json
    QML_FILES qml/Service.qml qml/DockerConfigurationSheet.qml qml/ContainersPage.qml
    SOURCES src/DockerSupport.h src/DockerSupport.cpp src/Containers.h src/Containers.cpp
)
target_link_libraries(kodeplugin_docker PRIVATE docker_core)

foreach(target docker_core kodeplugin_docker)
    target_compile_options(${target} PRIVATE -fno-exceptions -Wall -Wextra)
endforeach()

enable_testing()
add_subdirectory(tests)
