cmake_minimum_required(VERSION 3.24)
project(pier VERSION 0.1.0 LANGUAGES CXX)
include(GNUInstallDirs)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Qt6 6.6 REQUIRED COMPONENTS Core Gui Quick Qml Widgets DBus Test)
find_package(KF6Config REQUIRED)
find_package(KF6WindowSystem REQUIRED)
find_package(KF6KIO REQUIRED)
find_package(LayerShellQt REQUIRED)
find_package(LibTaskManager REQUIRED)

qt_standard_project_setup(REQUIRES 6.6)
# Qt's default install RUNPATH is $ORIGIN:$ORIGIN/../lib: a stray libQt6*.so in ~/.local/bin or
# ~/.local/lib would be loaded by the dock. Pier only uses system libraries, so install without one.
set(CMAKE_SKIP_INSTALL_RPATH ON)

# the zoom: pure maths + per-frame state, no GUI (unit-tested on its own)
add_library(pier_core STATIC src/zoommath.cpp src/docklayout.cpp)
target_include_directories(pier_core PUBLIC src)
target_link_libraries(pier_core PUBLIC Qt6::Core)
target_compile_options(pier_core PRIVATE -Wall -Wextra)

qt_add_executable(pier src/main.cpp src/dockbackend.cpp src/pierconfig.cpp src/settingsmodel.cpp)
qt_add_qml_module(pier
    URI Pier
    VERSION 1.0
    QML_FILES qml/Dock.qml qml/SettingsWindow.qml
)
# By default Qt compiles the QML to C++ that calls Qt's private API: such a binary may not start on
# another Qt minor release. For packages: bytecode only, which a newer Qt recompiles from the source.
option(PIER_PORTABLE_QML "Keep the binary off Qt's private API (for distribution packages)" OFF)
if(PIER_PORTABLE_QML)
    set_target_properties(pier PROPERTIES QT_QMLCACHEGEN_ARGUMENTS "--only-bytecode")
endif()
target_link_libraries(pier PRIVATE
    pier_core
    Qt6::Quick Qt6::Qml Qt6::Widgets Qt6::DBus
    KF6::ConfigCore KF6::WindowSystem KF6::KIOGui
    LayerShellQt::Interface
    PW::LibTaskManager
)
target_compile_options(pier PRIVATE -Wall -Wextra)
target_compile_definitions(pier PRIVATE PIER_PLASMA_VERSION="${LibTaskManager_VERSION}")
install(TARGETS pier RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
# absolute Exec: ~/.local/bin is not on the Plasma session's PATH
configure_file(packaging/pier.desktop.in pier.desktop @ONLY)
configure_file(packaging/pier-settings.desktop.in pier-settings.desktop @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/pier.desktop ${CMAKE_CURRENT_BINARY_DIR}/pier-settings.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
# the user service: share/systemd/user is searched under ~/.local, /usr/local and /usr alike; the
# distribution packages pass lib/systemd/user
set(PIER_SYSTEMD_USER_DIR ${CMAKE_INSTALL_DATADIR}/systemd/user CACHE STRING "Where the systemd user unit goes")
configure_file(packaging/pier.service.in pier.service @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/pier.service DESTINATION ${PIER_SYSTEMD_USER_DIR})

# True Glass: a small KWin effect (only built when KWin's development files are installed)
option(PIER_TRUEGLASS "Build the True Glass KWin effect" ON)
if(PIER_TRUEGLASS)
    find_package(KWin QUIET)
    if(KWin_FOUND)
        add_subdirectory(effect)
    else()
        message(STATUS "KWin development files not found: the True Glass effect is not built")
    endif()
endif()

enable_testing()
qt_add_executable(test_layout tests/test_layout.cpp)
target_link_libraries(test_layout PRIVATE pier_core Qt6::Test)

# settings window model + pierrc schema: runs offscreen on Qt's test config dir, no session bus
add_executable(test_settings tests/test_settings.cpp src/pierconfig.cpp src/settingsmodel.cpp)
target_include_directories(test_settings PRIVATE src)
target_link_libraries(test_settings PRIVATE Qt6::Gui Qt6::Test Qt6::DBus KF6::ConfigCore)
add_test(NAME test_settings COMMAND test_settings)
add_test(NAME layout COMMAND test_layout)
