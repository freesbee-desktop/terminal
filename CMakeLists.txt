cmake_minimum_required(VERSION 3.21)
project(freesbee-terminal VERSION 0.45.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(CTest)
include(GNUInstallDirs)

# ---------------------------------------------------------------- Qt 6
find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Qml Quick)
qt_standard_project_setup(REQUIRES 6.5)

if(QT_KNOWN_POLICY_QTP0004)
    qt_policy(SET QTP0004 NEW)
endif()
if(QT_KNOWN_POLICY_QTP0005)
    qt_policy(SET QTP0005 NEW)
endif()

# ---------------------------------------------------------------- libvterm
# Prefer system libvterm (pkg install libvterm on FreeBSD). If not installed,
# fetch and build libvterm v0.3.3 statically as a fallback.
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(VTERM QUIET IMPORTED_TARGET vterm)
endif()

if(TARGET PkgConfig::VTERM)
    set(TERMINAL_VTERM_TARGET PkgConfig::VTERM)
    message(STATUS "freesbee-terminal: using system libvterm (${VTERM_VERSION})")
else()
    include(FetchContent)
    FetchContent_Declare(libvterm
        GIT_REPOSITORY https://github.com/neovim/libvterm.git
        GIT_TAG        v0.3.3
    )
    FetchContent_MakeAvailable(libvterm)

    find_program(PERL_EXECUTABLE perl REQUIRED)
    file(GLOB _vterm_tbl_files "${libvterm_SOURCE_DIR}/src/encoding/*.tbl")
    set(_vterm_inc_dir "${CMAKE_CURRENT_BINARY_DIR}/vterm_gen/encoding")
    file(MAKE_DIRECTORY "${_vterm_inc_dir}")
    set(_vterm_inc_files)
    foreach(_tbl IN LISTS _vterm_tbl_files)
        get_filename_component(_name "${_tbl}" NAME_WE)
        set(_inc "${_vterm_inc_dir}/${_name}.inc")
        add_custom_command(
            OUTPUT "${_inc}"
            COMMAND "${PERL_EXECUTABLE}" -CSD "${libvterm_SOURCE_DIR}/tbl2inc_c.pl" "${_tbl}" > "${_inc}"
            DEPENDS "${_tbl}" "${libvterm_SOURCE_DIR}/tbl2inc_c.pl"
            COMMENT "Generating libvterm encoding table ${_name}.inc"
        )
        list(APPEND _vterm_inc_files "${_inc}")
    endforeach()

    add_library(vterm_bundled STATIC
        "${libvterm_SOURCE_DIR}/src/encoding.c"
        "${libvterm_SOURCE_DIR}/src/keyboard.c"
        "${libvterm_SOURCE_DIR}/src/mouse.c"
        "${libvterm_SOURCE_DIR}/src/parser.c"
        "${libvterm_SOURCE_DIR}/src/pen.c"
        "${libvterm_SOURCE_DIR}/src/screen.c"
        "${libvterm_SOURCE_DIR}/src/state.c"
        "${libvterm_SOURCE_DIR}/src/unicode.c"
        "${libvterm_SOURCE_DIR}/src/vterm.c"
        ${_vterm_inc_files}
    )
    target_include_directories(vterm_bundled
        PUBLIC "${libvterm_SOURCE_DIR}/include"
        PRIVATE "${libvterm_SOURCE_DIR}/src" "${CMAKE_CURRENT_BINARY_DIR}/vterm_gen"
    )
    set(TERMINAL_VTERM_TARGET vterm_bundled)
    message(STATUS "freesbee-terminal: building bundled libvterm v0.3.3")
endif()

# ---------------------------------------------------------------- Terminal engine library
add_library(terminal_engine STATIC
    src/engine/terminal_engine.h
    src/engine/vterm_engine.h
    src/engine/vterm_engine.cpp
)
target_include_directories(terminal_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(terminal_engine PUBLIC Qt6::Core ${TERMINAL_VTERM_TARGET})

if(BUILD_TESTING)
    add_executable(test_engine tests/test_engine.cpp)
    target_link_libraries(test_engine PRIVATE terminal_engine)
    add_test(NAME terminal_engine COMMAND test_engine)
endif()

# ---------------------------------------------------------------- FreesbeeUI
# An installed Freesbee first (its port installs FreesbeeUI's package, so a
# port of this app downloads nothing while building); without one, fetch
# freesbee and build FreesbeeUI into this app.
if(NOT TARGET FreesbeeUI::FreesbeeUI)
    find_package(FreesbeeUI 0.45 QUIET)
endif()
if(NOT TARGET FreesbeeUI::FreesbeeUI)
    set(FREESBEE_GIT_REPOSITORY "https://github.com/freesbee-desktop/freesbee.git"
        CACHE STRING "Freesbee git repository")
    set(FREESBEE_GIT_TAG "v0.45.0"
        CACHE STRING "Freesbee branch or tag")

    include(FetchContent)
    FetchContent_Declare(freesbee
        GIT_REPOSITORY ${FREESBEE_GIT_REPOSITORY}
        GIT_TAG        ${FREESBEE_GIT_TAG}
    )
    FetchContent_MakeAvailable(freesbee)
endif()

# ---------------------------------------------------------------- Application
qt_add_executable(freesbee-terminal
    src/main.cpp
    src/engine/pty_process.h
    src/engine/pty_process.cpp
    src/terminal_item.h
    src/terminal_item.cpp
    src/terminal_controller.h
    src/terminal_controller.cpp
)

set(TERMINAL_QML_FILES
    qml/Main.qml
    qml/TerminalView.qml
    qml/AboutDialog.qml
)
foreach(_qml IN LISTS TERMINAL_QML_FILES)
    get_filename_component(_qml_name "${_qml}" NAME)
    set_source_files_properties("${_qml}" PROPERTIES QT_RESOURCE_ALIAS "${_qml_name}")
endforeach()

# The QML modules this app's QML imports: the targets when FreesbeeUI is
# built here, the installed modules (by URI) otherwise.
if(TARGET FreesbeeUI)
    set(_freesbee_qml_dependencies TARGET FreesbeeUI TARGET Mahina)
else()
    set(_freesbee_qml_dependencies Freesbee.UI Mahina)
endif()
qt_add_qml_module(freesbee-terminal
    URI Freesbee.Terminal
    VERSION 1.0
    DEPENDENCIES ${_freesbee_qml_dependencies}
    QML_FILES ${TERMINAL_QML_FILES}
    RESOURCES
        assets/icons/freesbee-terminal.svg
)

target_include_directories(freesbee-terminal PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_definitions(freesbee-terminal PRIVATE
    TERMINAL_VERSION="${PROJECT_VERSION}"
    TERMINAL_BUILD_TRANSLATIONS="${CMAKE_BINARY_DIR}/translations"
    TERMINAL_INSTALL_TRANSLATIONS="${CMAKE_INSTALL_FULL_DATADIR}/freesbee-terminal/translations"
)

# forkpty lives in libutil on FreeBSD and Linux (glibc < 2.34).
find_library(UTIL_LIBRARY util)

if(BUILD_TESTING)
    add_executable(test_pty tests/test_pty.cpp src/engine/pty_process.h src/engine/pty_process.cpp)
    target_include_directories(test_pty PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(test_pty PRIVATE Qt6::Core $<$<BOOL:${UTIL_LIBRARY}>:${UTIL_LIBRARY}>)
    add_test(NAME terminal_pty COMMAND test_pty)
    set_tests_properties(terminal_pty PROPERTIES TIMEOUT 60)
endif()
target_link_libraries(freesbee-terminal PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    FreesbeeUI::FreesbeeUI
    terminal_engine
    $<$<BOOL:${UTIL_LIBRARY}>:${UTIL_LIBRARY}>
)

add_subdirectory(translations)

# ---------------------------------------------------------------- Install
install(TARGETS freesbee-terminal RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES freesbee-terminal.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES assets/icons/freesbee-terminal.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/docs/help/
        DESTINATION ${CMAKE_INSTALL_DATADIR}/freesbee/help)
