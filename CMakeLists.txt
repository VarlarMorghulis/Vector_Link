cmake_minimum_required(VERSION 3.22)
project(Vector_Link VERSION 2026.12.8 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(DEFINED ENV{QTDIR})
    list(APPEND CMAKE_PREFIX_PATH "$ENV{QTDIR}")
endif()
find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets SerialPort PrintSupport Network)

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

# Shared targets keep the application and the regression suite on the same code.
add_library(VectorLinkCore STATIC
    src/analysis/gainproposal.cpp
    src/analysis/gainproposal.h
    src/analysis/sweepplan.cpp
    src/analysis/sweepplan.h
    src/device/demodevice.cpp
    src/device/demodevice.h
    src/device/devicesession.cpp
    src/device/devicesession.h
    src/device/vectorlinkprotocol.cpp
    src/device/vectorlinkprotocol.h
    src/device/waveformstream.cpp
    src/device/waveformstream.h
    src/parameters/parameter_catalog.cpp
    src/parameters/parameter_catalog.h
    src/update/appupdater.cpp
    src/update/appupdater.h
    src/waveform/mathchannel.cpp
    src/waveform/mathchannel.h
    src/waveform/waveformcsv.cpp
    src/waveform/waveformcsv.h
    src/waveform/waveforminteraction.cpp
    src/waveform/waveforminteraction.h
)
target_include_directories(VectorLinkCore PUBLIC
    src/device src/parameters src/waveform src/analysis src/update)
target_compile_definitions(VectorLinkCore PUBLIC VECTOR_LINK_VERSION="${PROJECT_VERSION}")
target_link_libraries(VectorLinkCore PUBLIC Qt6::Core Qt6::SerialPort Qt6::Network)

add_library(QCustomPlot STATIC third_party/qcustomplot/qcustomplot.cpp third_party/qcustomplot/qcustomplot.h)
target_link_libraries(QCustomPlot PUBLIC Qt6::Widgets Qt6::PrintSupport)
target_include_directories(QCustomPlot PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
if(MINGW)
    target_compile_options(QCustomPlot PRIVATE -Wa,-mbig-obj)
endif()

# OBJECT ensures that Qt resource initializers also reach each UI test.
add_library(VectorLinkUI OBJECT
    src/ai/aipolicy.h
    src/ai/mcpbridge.cpp
    src/ai/mcpbridge.h
    src/ai/modefields.h
    src/analysis/bodeplot.cpp
    src/analysis/bodeplot.h
    src/app/sessionrunner.cpp
    src/app/sessionrunner.h
    src/app/mainwindow.cpp
    src/app/mainwindow.h
    src/app/mainwindow_ai.cpp
    src/app/mainwindow_analysis.cpp
    src/app/mainwindow_controls.cpp
    src/app/mainwindow_debug.cpp
    src/app/mainwindow_firmware.cpp
    src/app/mainwindow_math.cpp
    src/app/mainwindow_navigation.cpp
    src/app/mainwindow_parameters.cpp
    src/app/mainwindow_plot.cpp
    src/app/mainwindow_serial.cpp
    src/app/mainwindow_settings.cpp
    src/app/mainwindow_tools.cpp
    src/ui/binarychoicebutton.h
    src/ui/channelwidgets.cpp
    src/ui/channelwidgets.h
    src/ui/firmwareprogressbar.cpp
    src/ui/firmwareprogressbar.h
    src/ui/numericinput.h
    src/ui/onboardingoverlay.cpp
    src/ui/onboardingoverlay.h
    src/ui/pilltooltip.cpp
    src/ui/pilltooltip.h
    src/ui/releasenotesdialog.cpp
    src/ui/releasenotesdialog.h
    src/ui/styledmessagedialog.cpp
    src/ui/styledmessagedialog.h
    src/ui/uiiconutils.cpp
    src/ui/uiiconutils.h
    src/update/firmwareupdater.cpp
    src/update/firmwareupdater.h
    src/waveform/plotwidget.cpp
    src/waveform/plotwidget.h
    src/waveform/waveformuistyle.cpp
    src/waveform/waveformuistyle.h
    resources/resources.qrc
    "${CMAKE_CURRENT_BINARY_DIR}/agent.qrc"
)
target_include_directories(VectorLinkUI PUBLIC src/app src/ui src/ai)
target_link_libraries(VectorLinkUI PUBLIC VectorLinkCore QCustomPlot)

qt_add_executable(Vector_Link WIN32 src/main.cpp resources/app.rc)
target_link_libraries(Vector_Link PRIVATE VectorLinkUI)
target_compile_definitions(Vector_Link PRIVATE
    VECTOR_LINK_PRODUCT_VERSION=${PROJECT_VERSION}
    "VECTOR_LINK_FILE_VERSION=${PROJECT_VERSION_MAJOR},${PROJECT_VERSION_MINOR},${PROJECT_VERSION_PATCH},0")
if(WIN32)
    add_custom_command(TARGET Vector_Link PRE_LINK
        COMMAND "${CMAKE_COMMAND}" "-Dtarget=$<TARGET_FILE:Vector_Link>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/scripts/prepare_link.cmake" VERBATIM)
endif()
install(TARGETS Vector_Link RUNTIME DESTINATION bin)

option(BUILD_TESTING "Build Vector Link regression tests" OFF)
include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
