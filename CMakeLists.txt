cmake_minimum_required(VERSION 3.16)

project(BTD5-Save-Transfer-Tool VERSION 0.1 LANGUAGES CXX)

set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets Network LinguistTools)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets Network LinguistTools)

set(TS_FILES BTD5-Save-Transfer-Tool_es_US.ts)

set(PROJECT_SOURCES
    main.cpp
    mainwindow.cpp
    mainwindow.h
    mainwindow.ui

    dgutil.cpp
    dgutil.h

    adb.cpp
    adb.h

    iosbackend.cpp
    iosbackend.h

    outlinelabel.cpp
    outlinelabel.h

    resources.qrc
    ${TS_FILES}
)

if(${QT_VERSION_MAJOR} GREATER_EQUAL 6)
    qt_add_executable(BTD5-Save-Transfer-Tool
        MANUAL_FINALIZATION
        ${PROJECT_SOURCES}
    )

    qt_create_translation(QM_FILES ${CMAKE_SOURCE_DIR} ${TS_FILES})
else()
    if(ANDROID)
        add_library(BTD5-Save-Transfer-Tool SHARED
            ${PROJECT_SOURCES}
        )
    else()
        add_executable(BTD5-Save-Transfer-Tool
            ${PROJECT_SOURCES}
        )
    endif()

    qt5_create_translation(QM_FILES ${CMAKE_SOURCE_DIR} ${TS_FILES})
endif()

if(APPLE)
    set_target_properties(BTD5-Save-Transfer-Tool PROPERTIES
        MACOSX_BUNDLE TRUE
    )
endif()

target_include_directories(BTD5-Save-Transfer-Tool
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(BTD5-Save-Transfer-Tool PRIVATE
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Network
)

# Optional iOS-over-USB support. The desktop application still builds without
# these libraries, but the iOS backend reports that the feature is unavailable.
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(LIBSSH2 QUIET IMPORTED_TARGET libssh2)
    pkg_check_modules(LIBPLIST QUIET IMPORTED_TARGET libplist-2.0)
    if(NOT LIBPLIST_FOUND)
        pkg_check_modules(LIBPLIST QUIET IMPORTED_TARGET libplist)
    endif()
    if(LIBSSH2_FOUND AND LIBPLIST_FOUND)
        target_compile_definitions(BTD5-Save-Transfer-Tool PRIVATE HAVE_IOS_TRANSFER_DEPS)
        target_link_libraries(BTD5-Save-Transfer-Tool PRIVATE PkgConfig::LIBSSH2 PkgConfig::LIBPLIST)
        message(STATUS "iOS transfer support enabled (libssh2 + libplist). iproxy is required at runtime.")
    else()
        message(STATUS "iOS transfer support disabled: install libssh2 and libplist development packages.")
    endif()
endif()

# Qt for iOS sets MACOSX_BUNDLE_GUI_IDENTIFIER automatically since Qt 6.1.
# If you are developing for iOS or macOS you should consider setting an
# explicit, fixed bundle identifier manually though.
if(${QT_VERSION} VERSION_LESS 6.1.0)
  set(BUNDLE_ID_OPTION MACOSX_BUNDLE_GUI_IDENTIFIER com.example.BTD5-Save-Transfer-Tool)
endif()
set_target_properties(BTD5-Save-Transfer-Tool PROPERTIES
    ${BUNDLE_ID_OPTION}
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
)

include(GNUInstallDirs)
install(TARGETS BTD5-Save-Transfer-Tool
    BUNDLE DESTINATION .
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

if(QT_VERSION_MAJOR EQUAL 6)
    qt_finalize_executable(BTD5-Save-Transfer-Tool)
endif()
