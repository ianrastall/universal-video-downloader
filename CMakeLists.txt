cmake_minimum_required(VERSION 3.28)
project(UniversalVideoDownloader VERSION 0.4.1 LANGUAGES C CXX)

include(FetchContent)
FetchContent_Declare(titania_ui
    GIT_REPOSITORY https://github.com/ianrastall/titania-ui.git
    GIT_TAG v0.3.0
    SOURCE_SUBDIR cmake
)
FetchContent_MakeAvailable(titania_ui)
include("${titania_ui_SOURCE_DIR}/cmake/TitaniaBuild.cmake")
titania_configure_project()
include(CTest)

add_subdirectory(core)
add_subdirectory(core_c)
add_subdirectory(cli)

if(TITANIA_BUILD_GUI)
    set(TITANIA_UI_DOCKING ON CACHE BOOL "Build Titania's docking library")
    add_subdirectory("${titania_ui_SOURCE_DIR}" "${titania_ui_BINARY_DIR}")
    add_subdirectory(services)
    target_compile_options(qtadvanceddocking-qt6 PRIVATE /wd4834) # ADS discards a Qt return value.
    add_subdirectory(viewmodels)
    add_subdirectory(app)
endif()

if(BUILD_TESTING)
    find_package(Catch2 3 CONFIG REQUIRED)
    add_subdirectory(tests)
endif()
