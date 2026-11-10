# mobarchy-zerotier: ZeroTier on and off, when it is needed (ADR 0054).
#
#   cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build
cmake_minimum_required(VERSION 3.21)
project(mobarchy-zerotier VERSION 0.1 LANGUAGES CXX)

find_package(Qt6 6.5 REQUIRED COMPONENTS Gui Quick)
qt_standard_project_setup(REQUIRES 6.5)
qt_policy(SET QTP0004 NEW)

qt_add_executable(mobarchy-zerotier src/main.cpp)
set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(mobarchy-zerotier
    URI Mobarchy.ZeroTier
    VERSION 1.0
    SOURCES src/zerotier.cpp src/zerotier.h src/themesource.cpp src/themesource.h
    QML_FILES qml/Main.qml qml/Theme.qml
)
target_include_directories(mobarchy-zerotier PRIVATE src)
target_link_libraries(mobarchy-zerotier PRIVATE Qt6::Gui Qt6::Quick)

install(TARGETS mobarchy-zerotier RUNTIME DESTINATION bin)
install(PROGRAMS helper DESTINATION lib/mobarchy-zerotier)
install(FILES org.mobarchy.ZeroTier.desktop DESTINATION share/applications)
install(FILES org.mobarchy.ZeroTier.svg DESTINATION share/icons/hicolor/scalable/apps)
