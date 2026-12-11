cmake_minimum_required(VERSION 3.22)

# Mengshee application version
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION.txt")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION.txt" MENGSHEE_VERSION)
string(STRIP "${MENGSHEE_VERSION}" MENGSHEE_VERSION)
if (NOT MENGSHEE_VERSION MATCHES "^([0-9]+)\\.([0-9]+)\\.([0-9]+)\\.([0-9]+)$")
    message(FATAL_ERROR "VERSION.txt must contain MAJOR.MINOR.PATCH.HOTFIX, got '${MENGSHEE_VERSION}'")
endif()
set(MENGSHEE_VERSION_MAJOR "${CMAKE_MATCH_1}")
set(MENGSHEE_VERSION_MINOR "${CMAKE_MATCH_2}")
set(MENGSHEE_VERSION_MICRO "${CMAKE_MATCH_3}")
set(MENGSHEE_VERSION_HOTFIX "${CMAKE_MATCH_4}")

project(mengshee VERSION ${MENGSHEE_VERSION})

set(QT_REQUIRED_VERSION "6.6.0") # Remember to update the QT_DEPRECATED_WARNINGS_SINCE below
set(KF_REQUIRED_VERSION "5.240.0") # Remember to update the KF_DEPRECATED_WARNINGS_SINCE below

set(FORCE_NOT_REQUIRED_DEPENDENCIES "" CACHE STRING "List (semicolon-separated) of dependencies that will be downgraded from REQUIRED to RECOMMENDED")

find_package(ECM ${KF_REQUIRED_VERSION} CONFIG REQUIRED)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH})

include(ECMInstallIcons)
include(ECMSetupVersion)
include(ECMOptionalAddSubdirectory)
include(GenerateExportHeader)
include(FeatureSummary)
include(ECMAddAppIcon)
include(KDECompilerSettings NO_POLICY_SCOPE)
include(KDEInstallDirs)
include(KDECMakeSettings)
include(ECMAddTests)
include(ECMAddAppIcon)
include(CMakePackageConfigHelpers)
include(ECMSetupQtPluginMacroNames)

function(set_okular_optional_package_properties _name _props)
    if(NOT "${_props}" STREQUAL "PROPERTIES")
        message(FATAL_ERROR "PROPERTIES keyword is missing in set_okular_optional_package_properties() call.")
    endif()

    set(options) # none
    set(oneValueArgs DESCRIPTION URL PURPOSE)
    set(multiValueArgs) # none

    CMAKE_PARSE_ARGUMENTS(_SPP "${options}" "${oneValueArgs}" "${multiValueArgs}"  ${ARGN})

    if(_SPP_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "Unknown keywords given to set_okular_optional_package_properties(): \"${_SPP_UNPARSED_ARGUMENTS}\"")
    endif()

    set(DEPENDENCY_TYPE "REQUIRED")
    if (${_name} IN_LIST FORCE_NOT_REQUIRED_DEPENDENCIES)
        set(DEPENDENCY_TYPE "RECOMMENDED")
    endif()
    set_package_properties(${_name} PROPERTIES
        TYPE ${DEPENDENCY_TYPE}
        DESCRIPTION ${_SPP_DESCRIPTION}
        URL ${_SPP_URL}
        PURPOSE "${_SPP_PURPOSE} You can make the dependency optional adding ${_name} to the FORCE_NOT_REQUIRED_DEPENDENCIES cmake option"
    )
endfunction()

set(BUILD_DESKTOP ON)

# append the plugins from the install tree folder to the QT_PLUGIN_PATH
if(UNIX)
    set(ENV{QT_PLUGIN_PATH} "$ENV{QT_PLUGIN_PATH}:${KDE_INSTALL_FULL_QTPLUGINDIR}")
elseif(WIN32)
    set(ENV{QT_PLUGIN_PATH} "$ENV{QT_PLUGIN_PATH};${KDE_INSTALL_FULL_QTPLUGINDIR}")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

ecm_setup_version(${PROJECT_VERSION}
                  VARIABLE_PREFIX OKULAR
                  VERSION_HEADER "${CMAKE_CURRENT_BINARY_DIR}/core/version.h"
                  PACKAGE_VERSION_FILE "${CMAKE_CURRENT_BINARY_DIR}/Okular6ConfigVersion.cmake")

find_package(Qt6 ${QT_REQUIRED_VERSION} CONFIG REQUIRED COMPONENTS Core Test Widgets PrintSupport Svg Xml Concurrent Network)

set(MENGSHEE_QSCINTILLA_ROOT
    ""
    CACHE PATH "Root of the QScintilla build used by the LaTeX note editor, containing qscintilla-src/ and qscintilla-build/release/; empty searches the windows-build workspace")
set(_mengshee_qscintilla_root "")
set(_mengshee_qscintilla_root_explicit FALSE)
if(MENGSHEE_QSCINTILLA_ROOT)
    set(_mengshee_qscintilla_root "${MENGSHEE_QSCINTILLA_ROOT}")
    set(_mengshee_qscintilla_root_explicit TRUE)
else()
    # windows-build/cmake/prepare-stemtex-runtime.cmake materializes these files
    # from the pinned StemTeX tag; StemTeX itself is a prebuilt runtime now.
    get_filename_component(_mengshee_workspace_qscintilla
        "${CMAKE_CURRENT_SOURCE_DIR}/windows-build-workspace/stemtex/qscintilla/third_party" ABSOLUTE)
    if(IS_DIRECTORY "${_mengshee_workspace_qscintilla}")
        set(_mengshee_qscintilla_root "${_mengshee_workspace_qscintilla}")
    endif()
    unset(_mengshee_workspace_qscintilla)
endif()
if(_mengshee_qscintilla_root)
    get_filename_component(_mengshee_qscintilla_root "${_mengshee_qscintilla_root}" ABSOLUTE)
    set(MENGSHEE_QSCINTILLA_INCLUDE_DIR "${_mengshee_qscintilla_root}/qscintilla-src/src")
    set(MENGSHEE_QSCINTILLA_SCINTILLA_INCLUDE_DIR "${_mengshee_qscintilla_root}/qscintilla-src/scintilla/include")
    set(MENGSHEE_QSCINTILLA_LIBRARY "${_mengshee_qscintilla_root}/qscintilla-build/release/qscintilla2_qt6.lib")
    set(MENGSHEE_QSCINTILLA_RUNTIME "${_mengshee_qscintilla_root}/qscintilla-build/release/qscintilla2_qt6.dll")
    if(EXISTS "${MENGSHEE_QSCINTILLA_INCLUDE_DIR}/Qsci/qsciscintilla.h" AND EXISTS "${MENGSHEE_QSCINTILLA_SCINTILLA_INCLUDE_DIR}/Scintilla.h" AND EXISTS "${MENGSHEE_QSCINTILLA_LIBRARY}" AND EXISTS "${MENGSHEE_QSCINTILLA_RUNTIME}")
        set(HAVE_QSCINTILLA 1)
        message(STATUS "Using QScintilla from ${_mengshee_qscintilla_root}")
    elseif(_mengshee_qscintilla_root_explicit)
        message(FATAL_ERROR "MENGSHEE_QSCINTILLA_ROOT is set but QScintilla headers/library/runtime were not found under ${_mengshee_qscintilla_root}")
    else()
        set(HAVE_QSCINTILLA 0)
        message(STATUS "QScintilla was not found under ${_mengshee_qscintilla_root}; QScintilla support is disabled")
    endif()
else()
    set(HAVE_QSCINTILLA 0)
    message(STATUS "QScintilla was not found; run windows-build/cmake/prepare-stemtex-runtime.cmake or pass -DMENGSHEE_QSCINTILLA_ROOT=<path>")
endif()
unset(_mengshee_qscintilla_root)
unset(_mengshee_qscintilla_root_explicit)

find_package(KF6 ${KF_REQUIRED_VERSION} REQUIRED COMPONENTS
    Archive
    Bookmarks
    Completion
    Config
    ConfigWidgets
    CoreAddons
    Crash
    I18n
    KIO
    ThreadWeaver
    WindowSystem
    XmlGui
    IconThemes
)

if (NOT WIN32)
    find_package(KF6Wallet ${KF_REQUIRED_VERSION})
    set_okular_optional_package_properties(KF6Wallet PROPERTIES
    PURPOSE "Required for document storing passwords in secure wallets.")
endif()
if(KF6Wallet_FOUND)
    set(HAVE_KWALLET 1)
else()
    set(HAVE_KWALLET 0)
endif()

find_package(KF6DocTools ${KF_REQUIRED_VERSION})
set_okular_optional_package_properties(KF6DocTools PROPERTIES
    PURPOSE "Required for compiling and installing the user documentation.")

find_package(Qt6Qml)
set_okular_optional_package_properties(Qt6Qml PROPERTIES
    PURPOSE "Required for supporting JavaScript in PDF documents")
if(TARGET Qt6::Qml)
    set(HAVE_JS 1)
else()
    set(HAVE_JS 0)
endif()

if (BUILD_DESKTOP)
    # shall we use DBus?
    # enabled per default on Linux & BSD systems
    set(USE_DBUS_DEFAULT OFF)
    if(UNIX)
        set(USE_DBUS_DEFAULT ON)
    endif()
    option(USE_DBUS "Build components using DBus (used for interprocess communication, external open in same instance and various presentation related bits)" ${USE_DBUS_DEFAULT})
    if(USE_DBUS)
        find_package(Qt6DBus REQUIRED)
        set(HAVE_DBUS 1)
    endif()

    find_package(KF6 ${KF_REQUIRED_VERSION} REQUIRED COMPONENTS Parts ColorScheme IconThemes TextWidgets WidgetsAddons)

    find_package(KF6Purpose)
    set_okular_optional_package_properties(KF6Purpose PROPERTIES
        DESCRIPTION "A framework for services and actions integration"
        PURPOSE "Required for enabling the share menu.")
    if (KF6Purpose_FOUND)
        set(HAVE_PURPOSE 1)
    else()
        set(HAVE_PURPOSE 0)
    endif()

    find_package(Qt6TextToSpeech ${QT_REQUIRED_VERSION} CONFIG)
    set_okular_optional_package_properties(Qt6TextToSpeech PROPERTIES
        PURPOSE "Enables speech features.")
    if (Qt6TextToSpeech_FOUND)
        set(HAVE_SPEECH 1)
    else()
        set(HAVE_SPEECH 0)
    endif()
endif()

if(NOT WIN32)
    if (Qt6Gui_VERSION VERSION_GREATER_EQUAL "6.10.0")
        find_package(Qt6GuiPrivate ${QT_REQUIRED_VERSION} REQUIRED)
    else()
        find_package(Qt6Gui REQUIRED COMPONENTS Private)
    endif()
    set(HAVE_X11 TRUE)
else()
    set(HAVE_X11 FALSE)
endif()

find_package(Qt6MultimediaWidgets ${QT_REQUIRED_VERSION} CONFIG)
set_okular_optional_package_properties(Qt6MultimediaWidgets PROPERTIES
    PURPOSE "Required for documents with audio or video elements.")

if (TARGET Qt6::MultimediaWidgets)
    set(HAVE_MULTIMEDIA 1)
else()
    set(HAVE_MULTIMEDIA 0)
endif()

set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} ${CMAKE_SOURCE_DIR}/cmake/modules)

find_package(ZLIB REQUIRED)

set(MENGSHEE_PDF_BACKEND "MuPDF" CACHE STRING "PDF backend: MuPDF or Poppler")
set_property(CACHE MENGSHEE_PDF_BACKEND PROPERTY STRINGS MuPDF Poppler)
option(MENGSHEE_PDF_ENGINE_MODULES "Install the single PDF plugin and the runtime engine modules (phase 2)" OFF)
if(MENGSHEE_PDF_BACKEND STREQUAL "MuPDF")
    list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake")
    find_package(MuPDF 1.28 REQUIRED)
elseif(MENGSHEE_PDF_BACKEND STREQUAL "Poppler")
    find_package(Poppler "24.08.0" COMPONENTS Qt6 REQUIRED)
else()
    message(FATAL_ERROR "Unknown PDF backend: ${MENGSHEE_PDF_BACKEND}")
endif()

option(MENGSHEE_ENABLE_OCR "Enable English OCR for PDF documents" ON)
if(MENGSHEE_ENABLE_OCR)
    find_package(Tesseract 5.0 CONFIG QUIET)
    if(Tesseract_FOUND AND TARGET Tesseract::libtesseract)
        # Tesseract's installed config target does not currently propagate its
        # public include directory.  Wrap it so consumers get a complete,
        # platform-independent interface.
        add_library(Tesseract::Tesseract INTERFACE IMPORTED)
        set_target_properties(Tesseract::Tesseract PROPERTIES
            INTERFACE_INCLUDE_DIRECTORIES "${Tesseract_INCLUDE_DIRS}"
            INTERFACE_LINK_LIBRARIES Tesseract::libtesseract
        )
    else()
        find_package(Tesseract 5.0 MODULE REQUIRED)
    endif()
    set(HAVE_TESSERACT 1)
else()
    set(HAVE_TESSERACT 0)
endif()

set(MENGSHEE_BUNDLED_TESSDATA_DIR "" CACHE PATH "Optional tessdata directory containing the English OCR model to install")
if(MENGSHEE_BUNDLED_TESSDATA_DIR)
    if(NOT EXISTS "${MENGSHEE_BUNDLED_TESSDATA_DIR}/eng.traineddata")
        message(FATAL_ERROR "MENGSHEE_BUNDLED_TESSDATA_DIR does not contain eng.traineddata: ${MENGSHEE_BUNDLED_TESSDATA_DIR}")
    endif()
    install(FILES "${MENGSHEE_BUNDLED_TESSDATA_DIR}/eng.traineddata"
            DESTINATION "${KDE_INSTALL_DATADIR}/mengshee/tessdata")
endif()

find_package(Freetype)
set_okular_optional_package_properties(Freetype PROPERTIES
        DESCRIPTION  "A font rendering engine"
        URL "https://www.freetype.org"
        PURPOSE "Provides freetype font support in the okular DVI generator.")

find_package(TIFF)
set_okular_optional_package_properties(TIFF PROPERTIES
        DESCRIPTION  "A library for reading and writing TIFF formatted files,"
        URL "http://www.libtiff.org"
        PURPOSE "Support for TIFF files in okular.")

set(LIBSPECTRE_MINIMUM_VERSION "0.2")
find_package(LibSpectre "${LIBSPECTRE_MINIMUM_VERSION}")
set_okular_optional_package_properties(LibSpectre PROPERTIES
        DESCRIPTION  "A PostScript rendering library"
        URL "https://libspectre.freedesktop.org"
        PURPOSE "Support for PS files in okular.")

find_package(KExiv2Qt6 CONFIG)
set_okular_optional_package_properties(KExiv2Qt6 PROPERTIES
        DESCRIPTION  "Wrapper around Exiv2 library"
        URL "https://commits.kde.org/libkexiv2"
        PURPOSE "Support for exif rotation in image files.")

find_package(DjVuLibre "3.5.28")
set_okular_optional_package_properties(DjVuLibre PROPERTIES
        DESCRIPTION  "A library for dealing with DjVu formatted files"
        URL "https://djvulibre.djvuzone.org"
        PURPOSE "Support for DjVu files in okular.")

find_package(EPub)
set_okular_optional_package_properties(EPub PROPERTIES
        DESCRIPTION  "A library for reading EPub documents"
        URL "http://sourceforge.net/projects/ebook-tools"
        PURPOSE "Support for EPub documents in Okular.")

find_package(QMobipocket6 "2" CONFIG)
set_okular_optional_package_properties(QMobiPocket6 PROPERTIES
        DESCRIPTION  "A library for reading Mobipocket documents"
        URL "https://commits.kde.org/kdegraphics-mobipocket"
        PURPOSE "Support for Mobipocket documents in Okular.")

find_package(Discount)
set_okular_optional_package_properties(Discount PROPERTIES
        DESCRIPTION "A library that gives you formatting functions suitable for marking down entire documents or lines of text"
        URL "https://www.pell.portland.or.us/~orc/Code/discount/"
        PURPOSE "Support for Markdown documents in Okular.")

add_definitions(-DTRANSLATION_DOMAIN="okular")
add_definitions(-DQT_DEPRECATED_WARNINGS_SINCE=0x060600)
add_definitions(-DKF_DEPRECATED_WARNINGS_SINCE=0x05F000)

if (Poppler_VERSION VERSION_LESS 24.10.0)
    add_definitions(-DHAVE_NEW_SIGNATURE_API=0)
else()
    add_definitions(-DHAVE_NEW_SIGNATURE_API=1)
endif()

if (Poppler_VERSION VERSION_LESS 24.12.0)
    add_definitions(-DHAVE_AUTOMATIC_SIGNATURE_FONT_SIZE=0)
else()
    add_definitions(-DHAVE_AUTOMATIC_SIGNATURE_FONT_SIZE=1)
endif()

include_directories(${CMAKE_CURRENT_SOURCE_DIR} core/synctex ${CMAKE_BINARY_DIR}/core)

option(BUILD_COVERAGE "Build the project with gcov support" OFF)
option(OKULAR_PDF_ONLY "Build only the PDF document generator" OFF)

if(BUILD_COVERAGE)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fprofile-arcs -ftest-coverage")
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -lgcov")
endif()

add_subdirectory( icons ) # an own directory for multi-size icons retrieved by KIconThemeLoader
add_subdirectory( part )
if(BUILD_DESKTOP)
    add_subdirectory( shell )
endif()
add_subdirectory( generators )

# Phase-2 PDF runtime. The single Okular plugin and the MuPDF engine module are
# targets; the Poppler engine module is the Poppler plugin DLL copied under its
# discoverable name by generators/poppler/CMakeLists.txt. The legacy generator
# install rules stay untouched: those DLLs remain the compatibility fallback.
# Off by default so a single-backend install tree keeps the legacy runtime; the
# Windows build driver turns it on with MENGSHEE_PDF_ENGINE_MODULES=ON.
if(MENGSHEE_PDF_ENGINE_MODULES)
    if(TARGET okularGenerator_mengshee_pdf)
        install(TARGETS okularGenerator_mengshee_pdf
            RUNTIME DESTINATION ${KDE_INSTALL_PLUGINDIR}/okular_generators
            LIBRARY DESTINATION ${KDE_INSTALL_PLUGINDIR}/okular_generators
            ARCHIVE DESTINATION ${KDE_INSTALL_LIBDIR}
        )
    endif()
    if(MENGSHEE_PDF_BACKEND STREQUAL "MuPDF" AND TARGET mengshee_pdf_engine_mupdf)
        install(TARGETS mengshee_pdf_engine_mupdf
            RUNTIME DESTINATION ${KDE_INSTALL_PLUGINDIR}/mengshee_pdf
            LIBRARY DESTINATION ${KDE_INSTALL_PLUGINDIR}/mengshee_pdf
            ARCHIVE DESTINATION ${KDE_INSTALL_LIBDIR}
        )
    endif()
    if(MENGSHEE_PDF_BACKEND STREQUAL "Poppler")
        # The POST_BUILD copy runs before the install target; installing it here
        # keeps a Poppler install tree self-describing for the dual-engine deploy.
        install(FILES "${CMAKE_BINARY_DIR}/bin/MengsheePdfEnginePoppler.dll"
            DESTINATION ${KDE_INSTALL_PLUGINDIR}/mengshee_pdf
        )
    endif()
endif()

if(BUILD_TESTING)
   add_subdirectory( autotests )
endif()

add_executable(annotationtooldefaults_test EXCLUDE_FROM_ALL autotests/annotationtooldefaultstest.cpp)
target_compile_definitions(annotationtooldefaults_test PRIVATE ANNOTATION_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/part/data/")
target_link_libraries(annotationtooldefaults_test PRIVATE okularpart okularcore Qt6::Widgets Qt6::Test KF6::ConfigCore KF6::Parts KF6::XmlGui)

add_executable(rectangleinteraction_test EXCLUDE_FROM_ALL autotests/rectangleinteractiontest.cpp)
target_link_libraries(rectangleinteraction_test PRIVATE Qt6::Test Qt6::Gui)
add_executable(printpreview_test EXCLUDE_FROM_ALL autotests/printpreviewtest.cpp part/mengsheeprintdialog.cpp)
target_include_directories(printpreview_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(printpreview_test PRIVATE okularcore Qt6::Test Qt6::Widgets Qt6::PrintSupport Qt6::Concurrent KF6::I18n)

if(BUILD_TESTING)
    set_target_properties(annotationtooldefaults_test PROPERTIES EXCLUDE_FROM_ALL FALSE)
    add_test(NAME annotationtooldefaults_test COMMAND annotationtooldefaults_test)
    set_target_properties(rectangleinteraction_test PROPERTIES EXCLUDE_FROM_ALL FALSE)
    add_test(NAME rectangleinteraction_test COMMAND rectangleinteraction_test)
    set_target_properties(printpreview_test PROPERTIES EXCLUDE_FROM_ALL FALSE)
    add_test(NAME printpreview_test COMMAND printpreview_test)
endif()

if(KF6DocTools_FOUND)
    add_subdirectory(doc)
endif()

include(OkularConfigureChecks.cmake)

if(NOT WIN32)
 set(MATH_LIB m)
else(NOT WIN32)
 set(MATH_LIB)
endif(NOT WIN32)

# okularcore

set(okularcore_SRCS
   core/action.cpp
   core/annotations.cpp
   core/area.cpp
   core/audioplayer.cpp
   core/bookmarkmanager.cpp
   core/chooseenginedialog.cpp
   core/document.cpp
   core/documentcommands.cpp
   core/fontinfo.cpp
   core/form.cpp
   core/generator.cpp
   core/generator_p.cpp
   core/misc.cpp
   core/movie.cpp
   core/observer.cpp
   core/debug.cpp
   core/page.cpp
   core/pagecontroller.cpp
   core/pagesize.cpp
   core/pagetransition.cpp
   core/rotationjob.cpp
   core/scripter.cpp
   core/sound.cpp
   core/sourcereference.cpp
   core/textdocumentgenerator.cpp
   core/textdocumentsettings.cpp
   core/textpage.cpp
   core/tilesmanager.cpp
   core/utils.cpp
   core/view.cpp
   core/fileprinter.cpp
   core/printoptionswidget.cpp
   core/signatureutils.cpp
   core/script/event.cpp
   core/synctex/synctex_parser.c
   core/synctex/synctex_parser_utils.c
)
qt_add_resources(okularcore_SRCS
   core/script/builtin.qrc
   core/textreflow.qrc
)

ki18n_wrap_ui(okularcore_SRCS
   core/textdocumentsettings.ui
)

install( FILES
           core/action.h
           core/annotations.h
           core/area.h
           core/pdfcompression.h
           core/document.h
           core/readingview.h
           core/readingvieweditinginterface.h
           core/numberedcalloutnumberinginterface.h
           core/fontinfo.h
           core/form.h
           core/generator.h
           core/global.h
           core/page.h
           core/pagesize.h
           core/pagetransition.h
           core/signatureutils.h
           core/sound.h
           core/sourcereference.h
           core/textdocumentgenerator.h
           core/textdocumentsettings.h
           core/textpage.h
           core/tile.h
           core/utils.h
           core/fileprinter.h
           core/printpreviewrenderer.h
           core/printlayout.h
           core/printoptionswidget.h
           core/observer.h
           ${CMAKE_CURRENT_BINARY_DIR}/core/version.h
           ${CMAKE_CURRENT_BINARY_DIR}/core/okularcore_export.h
           ${CMAKE_CURRENT_BINARY_DIR}/settings_core.h
         DESTINATION ${KDE_INSTALL_INCLUDEDIR}/okular/core COMPONENT Devel)

install( FILES
           interfaces/configinterface.h
           interfaces/guiinterface.h
           interfaces/printinterface.h
           interfaces/saveinterface.h
           interfaces/viewerinterface.h
         DESTINATION ${KDE_INSTALL_INCLUDEDIR}/okular/interfaces COMPONENT Devel)

ki18n_wrap_ui(okularcore_SRCS
   core/chooseenginewidget.ui
)

kconfig_add_kcfg_files(okularcore_SRCS GENERATE_MOC conf/settings_core.kcfgc)

add_library(okularcore SHARED ${okularcore_SRCS})
generate_export_header(okularcore BASE_NAME okularcore EXPORT_FILE_NAME "${CMAKE_CURRENT_BINARY_DIR}/core/okularcore_export.h")
target_include_directories(okularcore PUBLIC "$<INSTALL_INTERFACE:${KDE_INSTALL_INCLUDEDIR}>")

# Extra library needed by imported synctex code on Windows
if(WIN32)
    set(SHLWAPI shlwapi)
endif(WIN32)

target_link_libraries(okularcore
PRIVATE
    ${SHLWAPI}
    KF6::Archive
    KF6::KIOCore
    KF6::KIOWidgets
    KF6::I18n
    KF6::ThreadWeaver
    KF6::Bookmarks
    Qt6::Svg
    ${MATH_LIB}
    ZLIB::ZLIB
PUBLIC  # these are included from the installed headers
    KF6::CoreAddons
    KF6::XmlGui
    KF6::ConfigGui
    Qt6::PrintSupport
    Qt6::Widgets
)
if (TARGET Qt6::MultimediaWidgets)
    target_link_libraries(okularcore PRIVATE Qt6::MultimediaWidgets)
endif()


if (KF6Wallet_FOUND)
    target_link_libraries(okularcore PRIVATE KF6::Wallet)
endif()
if (TARGET Qt6::Qml)
    target_sources(okularcore PRIVATE
            core/script/executor_js.cpp
            core/script/js_app.cpp
            core/script/js_data.cpp
            core/script/js_display.cpp
            core/script/js_document.cpp
            core/script/js_field.cpp
            core/script/js_fullscreen.cpp
            core/script/js_field.cpp
            core/script/js_spell.cpp
            core/script/js_util.cpp
            core/script/js_event.cpp
            core/script/js_ocg.cpp
            core/script/js_global.cpp
    )
    target_link_libraries(okularcore PRIVATE Qt6::Qml)
endif()

set_target_properties(okularcore PROPERTIES VERSION 4.0.0 SOVERSION 4 OUTPUT_NAME Okular6Core EXPORT_NAME Core)

install(TARGETS okularcore EXPORT Okular6Targets ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})

install(FILES conf/okular.kcfg DESTINATION ${KDE_INSTALL_KCFGDIR})
install(FILES conf/okular_core.kcfg DESTINATION ${KDE_INSTALL_KCFGDIR})
install(FILES core/data/text-reflow/SCOWL-Copyright.txt core/data/text-reflow/SOURCE.json DESTINATION share/licenses/scowl)

if(BUILD_DESKTOP)
  # okularpart
  set(okularpart_SRCS
    gui/certificatemodel.cpp
    gui/debug_ui.cpp
    gui/guiutils.cpp
    gui/pagepainter.cpp
    gui/signatureguiutils.cpp
    gui/signaturemodel.cpp
    gui/tocmodel.cpp
    part/preferencesdialog.cpp
    part/dlgaccessibility.cpp
    part/dlgaiservice.cpp
    part/aichat.cpp
    part/aipageanalysis.cpp
    part/aibridge.cpp
    part/aisearch.cpp
    part/glmlayout.cpp
    part/dlgdebug.cpp
    part/dlgeditor.cpp
    part/dlggeneral.cpp
    part/dlgannotations.cpp
    part/dlgperformance.cpp
    part/dlgpresentation.cpp
    part/editannottooldialog.cpp
    part/editdrawingtooldialog.cpp
    part/widgetannottools.cpp
    part/widgetconfigurationtoolsbase.cpp
    part/widgetdrawingtools.cpp
    part/documentworkspace.cpp
    part/pdfcompressiondialog.cpp
    part/part.cpp
    part/extensions.cpp
    part/embeddedfilesdialog.cpp
    part/actionbar.cpp
    part/annotationactionhandler.cpp
    part/annotwindow.cpp
    part/annotationmodel.cpp
    part/annotationpopup.cpp
    part/annotationpropertiesdialog.cpp
    part/annotationproxymodels.cpp
    part/annotationtools.cpp
    part/annotationwidgets.cpp
    part/bookmarklist.cpp
    part/certificateviewer.cpp
    part/colormodemenu.cpp
    part/cursorwraphelper.cpp
    part/drawingtoolactions.cpp
    part/fileprinterpreview.cpp
    part/mengsheeprintdialog.cpp
    part/imageexportdialog.cpp
    part/flattenedpdfexportdialog.cpp
    part/findbar.cpp
    part/formwidgets.cpp
    part/kleopatraintegration.h
    part/kleopatraintegration.cpp
    part/ktreeviewsearchline.cpp
    part/latexnoteutils.cpp
    part/latexrenderer.cpp
    part/latexrenderguards.cpp
    part/latexbackendfactory.cpp
    part/latex/mathjaxbackend.cpp
    part/latex/stemtexbackend.cpp
    part/latex/stemtexsource.cpp
    part/templatenoteutils.cpp
    part/minibar.cpp
    part/okmenutitle.cpp
    part/pageitemdelegate.cpp
    part/pagesizelabel.cpp
    part/pageviewannotator.cpp
    part/pageviewmouseannotation.cpp
    part/pageview.cpp
    part/magnifierview.cpp
    part/pageviewutils.cpp
    part/presentationsearchbar.cpp
    part/presentationwidget.cpp
    part/propertiesdialog.cpp
    part/revisionviewer.cpp
    part/searchlineedit.cpp
    part/searchwidget.cpp
    part/sidebar.cpp
    part/side_reviews.cpp
    part/thumbnaillist.cpp
    part/toc.cpp
    part/toggleactionmenu.cpp
    part/videowidget.cpp
    part/layers.cpp
    part/signaturepartutils.cpp
    part/signaturepartutilskeydelegate.cpp
    part/signaturepartutilsrecentimagesmodel.cpp
    part/signaturepartutilsimageitemdelegate.cpp
    part/signaturepropertiesdialog.cpp
    part/signaturepanel.cpp
    part/signingcertificatelistmodel.cpp
    part/part.qrc
    part/textcopy.cpp
  )
  ki18n_wrap_ui(okularpart_SRCS part/selectcertificatedialog.ui)

if (Qt6TextToSpeech_FOUND)
   set(okularpart_SRCS ${okularpart_SRCS}
      part/tts.cpp)
endif()

kconfig_add_kcfg_files(okularpart_SRCS GENERATE_MOC conf/settings.kcfgc conf/aiservicesettings.kcfgc conf/glmocrsettings.kcfgc)

add_library(okularpart SHARED ${okularpart_SRCS})
if(MENGSHEE_PDF_BACKEND STREQUAL "MuPDF")
    target_compile_definitions(okularpart PRIVATE MENGSHEE_USE_MUPDF=1)
    target_link_libraries(okularpart mengshee_pdf_runtime)
else()
    target_link_libraries(okularpart Poppler::Qt6)
endif()
generate_export_header(okularpart BASE_NAME okularpart)

target_link_libraries(okularpart okularcore
    ${MATH_LIB}
    Qt6::Svg
    Qt6::Concurrent
    Qt6::Network
    KF6::Archive
    KF6::Bookmarks
    KF6::I18n
    KF6::IconThemes
    KF6::KIOCore
    KF6::KIOWidgets
    KF6::Parts
    KF6::WindowSystem
    KF6::TextWidgets
    KF6::ColorScheme
)
if(HAVE_QSCINTILLA)
    target_compile_definitions(okularpart PRIVATE HAVE_QSCINTILLA=1 QSCINTILLA_DLL)
    target_include_directories(okularpart PRIVATE "${MENGSHEE_QSCINTILLA_INCLUDE_DIR}" "${MENGSHEE_QSCINTILLA_SCINTILLA_INCLUDE_DIR}")
    target_link_libraries(okularpart "${MENGSHEE_QSCINTILLA_LIBRARY}")
endif()
if (TARGET Qt6::DBus)
    target_link_libraries(okularpart Qt6::DBus)
endif()
if (TARGET Qt6::Qml)
    target_link_libraries(okularpart Qt6::Qml)
endif()
if (TARGET Qt6::MultimediaWidgets)
    target_link_libraries(okularpart Qt6::MultimediaWidgets)
endif()

if(KF6Wallet_FOUND)
    target_link_libraries(okularpart KF6::Wallet)
endif()

if (KF6Purpose_FOUND)
    target_link_libraries(okularpart KF6::PurposeWidgets)
endif()

set_target_properties(okularpart PROPERTIES PREFIX "")
set_target_properties(okularpart PROPERTIES LIBRARY_OUTPUT_DIRECTORY ${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/kf6/parts)

if (Qt6TextToSpeech_FOUND)
   target_link_libraries(okularpart Qt6::TextToSpeech)
endif()

# Instead install the part to this path so it can be found. On Windows the
# loadable DLL is the RUNTIME artifact; keep the import library out of the
# plugin directory.
install(TARGETS okularpart
    RUNTIME DESTINATION ${KDE_INSTALL_PLUGINDIR}/kf6/parts/
    LIBRARY DESTINATION ${KDE_INSTALL_PLUGINDIR}/kf6/parts/
    ARCHIVE DESTINATION ${KDE_INSTALL_LIBDIR}
)

endif()# End of BUILD_DESKTOP if


########### install files ###############

install(FILES mengshee.categories DESTINATION ${KDE_INSTALL_LOGGINGCATEGORIESDIR})

ki18n_install(po)
if(KF6DocTools_FOUND)
    kdoctools_install(po)
endif()

########### cmake files #################

set(CMAKECONFIG_INSTALL_DIR "${KDE_INSTALL_CMAKEPACKAGEDIR}/Okular6")
configure_package_config_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/Okular6Config.cmake.in"
  "${CMAKE_CURRENT_BINARY_DIR}/Okular6Config.cmake"
  INSTALL_DESTINATION  ${CMAKECONFIG_INSTALL_DIR}
)

install(FILES
  "${CMAKE_CURRENT_BINARY_DIR}/Okular6Config.cmake"
  "${CMAKE_CURRENT_BINARY_DIR}/Okular6ConfigVersion.cmake"
  DESTINATION "${CMAKECONFIG_INSTALL_DIR}"
  COMPONENT Devel
)

install(EXPORT Okular6Targets DESTINATION "${CMAKECONFIG_INSTALL_DIR}" FILE Okular6Targets.cmake NAMESPACE Okular::)

install(FILES
   core/stamps.svg
   DESTINATION ${KDE_INSTALL_DATADIR}/mengshee/pics)

########### summary #################

feature_summary(WHAT ALL FATAL_ON_MISSING_REQUIRED_PACKAGES)

message("-- Building Desktop User Interface: ${BUILD_DESKTOP}")
message("")
