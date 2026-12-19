cmake_minimum_required(VERSION 3.16)

project(Vector_Link VERSION 2026.12.4 LANGUAGES CXX RC)

if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MINGW)
    set_source_files_properties(third_party/qcustomplot/qcustomplot.cpp
        PROPERTIES COMPILE_OPTIONS "-Wa,-mbig-obj")
endif()

# Qt Creator normally supplies CMAKE_PREFIX_PATH through the active Kit. If a
# fresh cache loses that value (or keeps an unresolved Kit macro), recover the
# same Qt prefix before package discovery.
set(_vector_link_has_qt_prefix FALSE)
foreach(_vector_link_prefix IN LISTS CMAKE_PREFIX_PATH)
    if(EXISTS "${_vector_link_prefix}/lib/cmake/Qt6/Qt6Config.cmake" OR
       EXISTS "${_vector_link_prefix}/lib/cmake/Qt5/Qt5Config.cmake")
        set(_vector_link_has_qt_prefix TRUE)
        break()
    endif()
endforeach()
if((NOT DEFINED Qt6_DIR OR NOT EXISTS "${Qt6_DIR}/Qt6Config.cmake") AND
   (NOT DEFINED Qt5_DIR OR NOT EXISTS "${Qt5_DIR}/Qt5Config.cmake") AND
   NOT _vector_link_has_qt_prefix)
    set(_vector_link_qt_prefix "")
    if(DEFINED QT_QMAKE_EXECUTABLE AND EXISTS "${QT_QMAKE_EXECUTABLE}")
        get_filename_component(_vector_link_qt_bin "${QT_QMAKE_EXECUTABLE}" DIRECTORY)
        get_filename_component(_vector_link_qt_prefix "${_vector_link_qt_bin}" DIRECTORY)
    elseif(DEFINED ENV{QTDIR} AND EXISTS "$ENV{QTDIR}/lib/cmake/Qt6/Qt6Config.cmake")
        file(TO_CMAKE_PATH "$ENV{QTDIR}" _vector_link_qt_prefix)
    elseif(WIN32 AND EXISTS "D:/Qt/6.5.3/mingw_64/lib/cmake/Qt6/Qt6Config.cmake")
        set(_vector_link_qt_prefix "D:/Qt/6.5.3/mingw_64")
    endif()
    if(_vector_link_qt_prefix)
        list(PREPEND CMAKE_PREFIX_PATH "${_vector_link_qt_prefix}")
    endif()
    unset(_vector_link_qt_bin)
    unset(_vector_link_qt_prefix)
endif()
unset(_vector_link_has_qt_prefix)
unset(_vector_link_prefix)

find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets SerialPort PrintSupport Network)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets SerialPort PrintSupport Network)

set(DEVICE_SOURCES
        devicesession.cpp
        devicesession.h
        waveformstream.cpp
        waveformstream.h
        vectorlinkprotocol.cpp
        vectorlinkprotocol.h
)

# One source for offline help, MCP resources and the distributable skill.
set(ai_kit "${CMAKE_CURRENT_BINARY_DIR}/Vector_Link_AI_Kit.zip")
file(GLOB_RECURSE kit_files CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}"
    "mcp/*.md" "mcp/*.json" "mcp/*.toml" "mcp/*.ps1")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${kit_files})
execute_process(COMMAND "${CMAKE_COMMAND}" -E tar cf "${ai_kit}" --format=zip -- ${kit_files}
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" RESULT_VARIABLE kit_result)
if(NOT kit_result EQUAL 0)
    message(FATAL_ERROR "Could not package Vector Link AI Kit")
endif()
configure_file(resources/agent.qrc.in agent.qrc @ONLY)

set(PROJECT_SOURCES
        main.cpp
        appupdater.cpp
        appupdater.h
        releasenotesdialog.cpp
        releasenotesdialog.h
        onboardingoverlay.cpp
        onboardingoverlay.h
        firmwareupdater.cpp
        firmwareupdater.h
        firmwareprogressbar.cpp
        firmwareprogressbar.h
        ${DEVICE_SOURCES}
        sweepplan.cpp
        sweepplan.h
        parameter_catalog.cpp
        parameter_catalog.h
        mathchannel.cpp
        mathchannel.h
        mainwindow_math.cpp
        channelwidgets.h
        channelwidgets.cpp
        mainwindow_ai.cpp
        mainwindow_tools.cpp
        mainwindow_controls.cpp
        modefields.h
        aipolicy.h
        mcpbridge.cpp
        mcpbridge.h
        gainproposal.cpp
        gainproposal.h
        mainwindow.cpp
        mainwindow.h
        mainwindow_analysis.cpp
        mainwindow_debug.cpp
        mainwindow_firmware.cpp
        mainwindow_navigation.cpp
        mainwindow_parameters.cpp
        mainwindow_plot.cpp
        mainwindow_serial.cpp
        mainwindow_settings.cpp
        plotwidget.cpp
        plotwidget.h
        bodeplot.cpp
        bodeplot.h
        waveforminteraction.cpp
        waveforminteraction.h
        waveformuistyle.cpp
        waveformuistyle.h
        waveformcsv.cpp
        waveformcsv.h
        uiiconutils.cpp
        uiiconutils.h
        styledmessagedialog.cpp
        styledmessagedialog.h
        pilltooltip.cpp
        pilltooltip.h
        third_party/qcustomplot/qcustomplot.cpp
        third_party/qcustomplot/qcustomplot.h
        splashscreen.cpp
        splashscreen.h
        resources/resources.qrc
        "${CMAKE_CURRENT_BINARY_DIR}/agent.qrc"
)

if(WIN32)
    list(APPEND PROJECT_SOURCES resources/app.rc)
endif()

if(${QT_VERSION_MAJOR} GREATER_EQUAL 6)
    qt_add_executable(Vector_Link
        MANUAL_FINALIZATION
        ${PROJECT_SOURCES}
    )
# Define target properties for Android with Qt 6 as:
#    set_property(TARGET Vector_Link APPEND PROPERTY QT_ANDROID_PACKAGE_SOURCE_DIR
#                 ${CMAKE_CURRENT_SOURCE_DIR}/android)
# For more information, see https://doc.qt.io/qt-6/qt-add-executable.html#target-creation
else()
    if(ANDROID)
        add_library(Vector_Link SHARED
            ${PROJECT_SOURCES}
        )
# Define properties for Android with Qt 5 after find_package() calls as:
#    set(ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/android")
    else()
        add_executable(Vector_Link
            ${PROJECT_SOURCES}
        )
    endif()
endif()

target_compile_definitions(Vector_Link PRIVATE VECTOR_LINK_VERSION="${PROJECT_VERSION}")

# A long-lived --mcp process can keep the Windows linker output mapped.
if(WIN32)
    add_custom_command(TARGET Vector_Link PRE_LINK
        COMMAND "${CMAKE_COMMAND}" "-Dtarget=$<TARGET_FILE:Vector_Link>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/scripts/prepare_link.cmake"
        VERBATIM)
endif()

target_link_libraries(Vector_Link PRIVATE
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::SerialPort
    Qt${QT_VERSION_MAJOR}::PrintSupport
    Qt${QT_VERSION_MAJOR}::Network
)

# Qt for iOS sets MACOSX_BUNDLE_GUI_IDENTIFIER automatically since Qt 6.1.
# If you are developing for iOS or macOS you should consider setting an
# explicit, fixed bundle identifier manually though.
if(${QT_VERSION} VERSION_LESS 6.1.0)
  set(BUNDLE_ID_OPTION MACOSX_BUNDLE_GUI_IDENTIFIER com.example.Vector_Link)
endif()
set_target_properties(Vector_Link PROPERTIES
    ${BUNDLE_ID_OPTION}
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
)

include(GNUInstallDirs)
install(TARGETS Vector_Link
    BUNDLE DESTINATION .
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

if(QT_VERSION_MAJOR EQUAL 6)
    qt_finalize_executable(Vector_Link)
endif()

# Keep Qt Creator's normal project tree focused on the application. Enable
# explicitly with -DBUILD_TESTING=ON in a separate build directory for tests.
option(BUILD_TESTING "Build Vector Link regression tests" OFF)
include(CTest)
if(BUILD_TESTING)
    add_executable(devicesession_test tests/devicesession_test.cpp ${DEVICE_SOURCES}
        mathchannel.cpp mathchannel.h gainproposal.cpp gainproposal.h parameter_catalog.cpp)
    target_link_libraries(devicesession_test PRIVATE Qt${QT_VERSION_MAJOR}::Core Qt${QT_VERSION_MAJOR}::SerialPort)
    target_include_directories(devicesession_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME devicesession_test COMMAND devicesession_test)

    add_executable(appupdater_test
        tests/appupdater_test.cpp
        appupdater.cpp
        appupdater.h
    )
    target_link_libraries(appupdater_test PRIVATE
        Qt${QT_VERSION_MAJOR}::Core
        Qt${QT_VERSION_MAJOR}::Network
    )
    target_include_directories(appupdater_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME appupdater_test COMMAND appupdater_test)

    add_executable(waveformcsv_test tests/waveformcsv_test.cpp waveformcsv.cpp waveformcsv.h)
    target_link_libraries(waveformcsv_test PRIVATE Qt${QT_VERSION_MAJOR}::Core)
    target_include_directories(waveformcsv_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME waveformcsv_test COMMAND waveformcsv_test)
    add_executable(vectorlinkprotocol_test
        tests/vectorlinkprotocol_test.cpp
        vectorlinkprotocol.cpp
        vectorlinkprotocol.h
    )
    target_link_libraries(vectorlinkprotocol_test PRIVATE Qt${QT_VERSION_MAJOR}::Core)
    target_include_directories(vectorlinkprotocol_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME vectorlinkprotocol_test COMMAND vectorlinkprotocol_test)

    add_executable(waveforminteraction_test
        tests/waveforminteraction_test.cpp
        waveforminteraction.cpp
        waveforminteraction.h
    )
    target_link_libraries(waveforminteraction_test PRIVATE Qt${QT_VERSION_MAJOR}::Core)
    target_include_directories(waveforminteraction_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME waveforminteraction_test COMMAND waveforminteraction_test)

    add_executable(sweepplan_test
        tests/sweepplan_test.cpp
        sweepplan.cpp
        sweepplan.h
    )
    target_link_libraries(sweepplan_test PRIVATE Qt${QT_VERSION_MAJOR}::Core)
    target_include_directories(sweepplan_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME sweepplan_test COMMAND sweepplan_test)

    add_executable(bodeplot_test
        tests/bodeplot_test.cpp
        tests/bodeplot_resources.qrc
        bodeplot.cpp bodeplot.h
        sweepplan.cpp sweepplan.h
        uiiconutils.cpp uiiconutils.h
        waveformuistyle.cpp waveformuistyle.h
        plotwidget.cpp plotwidget.h
        waveforminteraction.cpp waveforminteraction.h
        third_party/qcustomplot/qcustomplot.cpp
        third_party/qcustomplot/qcustomplot.h
    )
    target_link_libraries(bodeplot_test PRIVATE
        Qt${QT_VERSION_MAJOR}::Widgets Qt${QT_VERSION_MAJOR}::PrintSupport)
    target_include_directories(bodeplot_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME bodeplot_test COMMAND bodeplot_test -platform offscreen)
    get_filename_component(_bode_qt_platforms
        "${Qt${QT_VERSION_MAJOR}_DIR}/../../../plugins/platforms" ABSOLUTE)
    set_tests_properties(bodeplot_test PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM_PLUGIN_PATH=${_bode_qt_platforms}")
    foreach(_plot_scale IN ITEMS 1.25 1.5)
        add_test(NAME bodeplot_dpi_${_plot_scale} COMMAND bodeplot_test -platform offscreen)
        set_tests_properties(bodeplot_dpi_${_plot_scale} PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM_PLUGIN_PATH=${_bode_qt_platforms};QT_SCALE_FACTOR=${_plot_scale}")
    endforeach()

    set(SETPOINT_TEST_SOURCES ${PROJECT_SOURCES})
    list(REMOVE_ITEM SETPOINT_TEST_SOURCES main.cpp resources/app.rc)
    add_executable(setpoint_safety_test
        tests/setpoint_safety_test.cpp
        ${SETPOINT_TEST_SOURCES}
    )
    target_compile_definitions(setpoint_safety_test PRIVATE VECTOR_LINK_VERSION="${PROJECT_VERSION}")
    target_link_libraries(setpoint_safety_test PRIVATE
        Qt${QT_VERSION_MAJOR}::Widgets
        Qt${QT_VERSION_MAJOR}::SerialPort
        Qt${QT_VERSION_MAJOR}::PrintSupport
        Qt${QT_VERSION_MAJOR}::Network
    )
    target_include_directories(setpoint_safety_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME setpoint_safety_test COMMAND setpoint_safety_test -platform offscreen)
    set_tests_properties(setpoint_safety_test PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM_PLUGIN_PATH=${_bode_qt_platforms}")

    add_executable(hidpi_icon_test
        tests/hidpi_icon_test.cpp
        tests/ai_integration_test.cpp
        ${SETPOINT_TEST_SOURCES}
    )
    target_compile_definitions(hidpi_icon_test PRIVATE VECTOR_LINK_VERSION="${PROJECT_VERSION}")
    target_link_libraries(hidpi_icon_test PRIVATE
        Qt${QT_VERSION_MAJOR}::Widgets
        Qt${QT_VERSION_MAJOR}::SerialPort
        Qt${QT_VERSION_MAJOR}::PrintSupport
        Qt${QT_VERSION_MAJOR}::Network
    )
    target_include_directories(hidpi_icon_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    foreach(_scale IN ITEMS 1.0 1.25 1.5 2.0)
        add_test(NAME ai_ui_${_scale} COMMAND hidpi_icon_test -platform offscreen --ai-test)
        set_tests_properties(ai_ui_${_scale} PROPERTIES RUN_SERIAL TRUE TIMEOUT 90
            ENVIRONMENT "QT_QPA_PLATFORM_PLUGIN_PATH=${_bode_qt_platforms};QT_SCALE_FACTOR=${_scale}")
    endforeach()
    foreach(_icon_scale IN ITEMS 1.0 1.25 1.5 2.0)
        add_test(NAME hidpi_icon_${_icon_scale} COMMAND hidpi_icon_test -platform offscreen)
        set_tests_properties(hidpi_icon_${_icon_scale} PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM_PLUGIN_PATH=${_bode_qt_platforms};QT_SCALE_FACTOR=${_icon_scale}")
    endforeach()
endif()
