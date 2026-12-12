cmake_minimum_required(VERSION 3.20)

get_filename_component(_script_dir "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)
get_filename_component(_windows_build_dir "${_script_dir}/.." ABSOLUTE)
get_filename_component(_default_source_root "${_windows_build_dir}/.." ABSOLUTE)
get_filename_component(_default_workspace_root "${_default_source_root}/windows-build-workspace" ABSOLUTE)
include("${_script_dir}/run-tree-common.cmake")
include("${_script_dir}/pdf-engine-modules.cmake")

function(mengshee_default_path variable default_value)
    if(NOT DEFINED ${variable} OR "${${variable}}" STREQUAL "")
        set(${variable} "${default_value}" PARENT_SCOPE)
    else()
        get_filename_component(_absolute_value "${${variable}}" ABSOLUTE)
        set(${variable} "${_absolute_value}" PARENT_SCOPE)
    endif()
endfunction()

function(mengshee_remove_inside path allowed_root)
    get_filename_component(_path "${path}" ABSOLUTE)
    get_filename_component(_allowed "${allowed_root}" ABSOLUTE)
    string(FIND "${_path}" "${_allowed}" _position)
    if(NOT _position EQUAL 0)
        message(FATAL_ERROR "Refusing to remove path outside ${_allowed}: ${_path}")
    endif()
    if(EXISTS "${_path}")
        file(REMOVE_RECURSE "${_path}")
    endif()
endfunction()

function(mengshee_sync_tree source destination allowed_root)
    get_filename_component(_source "${source}" ABSOLUTE)
    get_filename_component(_destination "${destination}" ABSOLUTE)
    if(NOT IS_DIRECTORY "${_source}")
        message(FATAL_ERROR "Cannot find source directory: ${_source}")
    endif()

    mengshee_remove_inside("${_destination}" "${allowed_root}")
    file(MAKE_DIRECTORY "${_destination}")
    file(COPY "${_source}/" DESTINATION "${_destination}")
endfunction()

function(mengshee_validate_file root relative_path)
    if(NOT EXISTS "${root}/${relative_path}")
        message(FATAL_ERROR "Missing staged file: ${relative_path}")
    endif()
endfunction()

function(mengshee_find_inno_setup out_var)
    set(_candidates)
    if(DEFINED ISCC AND NOT "${ISCC}" STREQUAL "")
        list(APPEND _candidates "${ISCC}")
    endif()
    if(DEFINED ENV{LOCALAPPDATA})
        list(APPEND _candidates "$ENV{LOCALAPPDATA}/Programs/Inno Setup 6/ISCC.exe")
    endif()
    if(DEFINED ENV{ProgramFiles})
        list(APPEND _candidates "$ENV{ProgramFiles}/Inno Setup 6/ISCC.exe")
    endif()
    list(APPEND _candidates
        "C:/Program Files/Inno Setup 6/ISCC.exe"
        "C:/Program Files (x86)/Inno Setup 6/ISCC.exe"
    )

    foreach(_candidate IN LISTS _candidates)
        if(EXISTS "${_candidate}")
            get_filename_component(_iscc "${_candidate}" ABSOLUTE)
            set(${out_var} "${_iscc}" PARENT_SCOPE)
            return()
        endif()
    endforeach()

    find_program(_iscc_from_path NAMES ISCC.exe ISCC)
    if(_iscc_from_path)
        set(${out_var} "${_iscc_from_path}" PARENT_SCOPE)
        return()
    endif()

    message(FATAL_ERROR "Cannot find Inno Setup compiler. Pass -DISCC=<path-to-ISCC.exe>.")
endfunction()

mengshee_default_path(SOURCE_ROOT "${_default_source_root}")
mengshee_default_path(WORKSPACE_ROOT "${_default_workspace_root}")
mengshee_default_path(INSTALL_PREFIX "${WORKSPACE_ROOT}/install/mengshee")
mengshee_default_path(STAGE_ROOT "${WORKSPACE_ROOT}/dist/mengshee-pdf/app")
mengshee_default_path(STEMTEX_COMPONENT_STAGE_ROOT "${WORKSPACE_ROOT}/dist/mengshee-pdf/optional/stemtex-support")
mengshee_pdf_engine_modules_enabled(MENGSHEE_PDF_ENGINE_MODULES)

if(NOT DEFINED VERSION OR "${VERSION}" STREQUAL "")
    file(READ "${SOURCE_ROOT}/VERSION.txt" VERSION)
    string(STRIP "${VERSION}" VERSION)
endif()
if(NOT VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "VERSION must be MAJOR.MINOR.PATCH.HOTFIX, got '${VERSION}'")
endif()
mengshee_default_path(OUTPUT_DIR "${WORKSPACE_ROOT}/dist/mengshee-${VERSION}")

if(NOT DEFINED FILE_VERSION OR "${FILE_VERSION}" STREQUAL "")
    set(FILE_VERSION "${VERSION}")
endif()
if(NOT FILE_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "FILE_VERSION must contain four numeric components, got '${FILE_VERSION}'")
endif()

if(DEFINED CLEAN_STAGE AND CLEAN_STAGE)
    mengshee_remove_inside("${STAGE_ROOT}" "${WORKSPACE_ROOT}")
    mengshee_remove_inside("${STEMTEX_COMPONENT_STAGE_ROOT}" "${WORKSPACE_ROOT}")
    mengshee_remove_inside("${WORKSPACE_ROOT}/dist/mengshee-stemtex-support" "${WORKSPACE_ROOT}")
endif()

message(STATUS "Mengshee Windows package stage")
message(STATUS "  Source root : ${SOURCE_ROOT}")
message(STATUS "  Install     : ${INSTALL_PREFIX}")
message(STATUS "  Stage       : ${STAGE_ROOT}")
if(SKIP_STEMTEX)
    message(STATUS "  StemTeX     : omitted")
else()
    message(STATUS "  StemTeX opt : ${STEMTEX_COMPONENT_STAGE_ROOT}")
endif()
message(STATUS "  Output      : ${OUTPUT_DIR}")
message(STATUS "  Version     : ${VERSION}")

mengshee_validate_file("${INSTALL_PREFIX}" "bin/mengshee.exe")
mengshee_sync_tree("${INSTALL_PREFIX}/bin" "${STAGE_ROOT}/bin" "${STAGE_ROOT}")
# Keep development-only artifacts out of the distributed runtime.
file(GLOB_RECURSE _debug_artifacts "${STAGE_ROOT}/bin/*.pdb" "${STAGE_ROOT}/bin/*.ilk")
if(_debug_artifacts)
    file(REMOVE ${_debug_artifacts})
endif()
file(REMOVE "${STAGE_ROOT}/bin/vc_redist.x64.exe" "${STAGE_ROOT}/bin/Mengshee-Test.cmd")

# License texts live under share/licenses, outside the bin tree. Sync them
# explicitly so a clean stage carries both engine licenses instead of relying
# on files left behind by an older stage.
if(IS_DIRECTORY "${INSTALL_PREFIX}/share/licenses")
    mengshee_sync_tree("${INSTALL_PREFIX}/share/licenses" "${STAGE_ROOT}/share/licenses" "${STAGE_ROOT}")
else()
    mengshee_remove_inside("${STAGE_ROOT}/share/licenses" "${STAGE_ROOT}")
endif()

# The stage decides its PDF shape: a single plugin means the phase-2 runtime,
# everything else keeps the legacy single-backend validation below. A partially
# installed phase-2 layout is rejected rather than packaged.
set(_stage_single_plugin "${STAGE_ROOT}/bin/plugins/okular_generators/okularGenerator_mengshee_pdf.dll")
set(_stage_mupdf_module "${STAGE_ROOT}/bin/plugins/mengshee_pdf/MengsheePdfEngineMuPdf.dll")
set(_stage_poppler_module "${STAGE_ROOT}/bin/plugins/mengshee_pdf/MengsheePdfEnginePoppler.dll")
if(MENGSHEE_PDF_ENGINE_MODULES OR EXISTS "${_stage_single_plugin}" OR EXISTS "${_stage_mupdf_module}" OR EXISTS "${_stage_poppler_module}")
    set(_stage_engine_modules ON)
else()
    set(_stage_engine_modules OFF)
endif()

# These fonts belong to the mandatory core component, never StemTeX support.
include("${CMAKE_CURRENT_LIST_DIR}/pdf-base14-fonts.cmake")
mengshee_stage_pdf_base14_fonts("${SOURCE_ROOT}" "${INSTALL_PREFIX}" "${STAGE_ROOT}")

if(IS_DIRECTORY "${INSTALL_PREFIX}/share/poppler")
    mengshee_sync_tree("${INSTALL_PREFIX}/share/poppler" "${STAGE_ROOT}/share/poppler" "${STAGE_ROOT}")
elseif(_stage_engine_modules)
    message(FATAL_ERROR
        "The staged runtime contains PDF engine modules but no Poppler CMap/CID data under "
        "${INSTALL_PREFIX}/share/poppler. Redeploy with MENGSHEE_PDF_ENGINE_MODULES=ON."
    )
else()
    mengshee_remove_inside("${STAGE_ROOT}/share/poppler" "${STAGE_ROOT}")
    if(NOT MENGSHEE_PDF_BACKEND STREQUAL "MuPDF")
        message(WARNING "Poppler CMap/CID data was not found under ${INSTALL_PREFIX}/share/poppler.")
    endif()
endif()

if(SKIP_STEMTEX)
    mengshee_remove_inside("${STAGE_ROOT}/StemTeX" "${STAGE_ROOT}")
    mengshee_remove_inside("${STEMTEX_COMPONENT_STAGE_ROOT}" "${WORKSPACE_ROOT}")
    file(REMOVE "${STAGE_ROOT}/bin/stemtex-profile-creator.exe")
elseif(IS_DIRECTORY "${INSTALL_PREFIX}/StemTeX")
    mengshee_validate_file("${INSTALL_PREFIX}" "bin/stemtex-profile-creator.exe")
    mengshee_validate_file("${INSTALL_PREFIX}" "StemTeX/runtime/VERSION")
    mengshee_validate_file("${INSTALL_PREFIX}" "StemTeX/runtime/bin/sdk/stemtex-renderer.dll")
    mengshee_validate_file("${INSTALL_PREFIX}" "StemTeX/runtime/bin/sdk/stemtex-profile.dll")
    mengshee_validate_file("${INSTALL_PREFIX}" "StemTeX/runtime/bin/windows/stemtex-worker-host.exe")
    mengshee_validate_file("${INSTALL_PREFIX}" "StemTeX/runtime/bin/windows/xetexdaemon.exe")
    mengshee_validate_file("${INSTALL_PREFIX}" "StemTeX/runtime/bin/windows/xdvipdfmxdaemon.exe")
    mengshee_validate_file("${INSTALL_PREFIX}" "StemTeX/runtime/bin/windows/dvipdfmxdaemon.dll")
    mengshee_validate_file("${INSTALL_PREFIX}" "StemTeX/runtime/bin/windows/dvisvgmdaemon.exe")
    mengshee_validate_file("${INSTALL_PREFIX}" "StemTeX/runtime/bin/windows/dvisvgmdaemon.dll")
    mengshee_validate_file("${INSTALL_PREFIX}" "StemTeX/gui/profiles/unicodemath/preamble.tex")
    mengshee_validate_file("${INSTALL_PREFIX}" "StemTeX/gui/profiles/unicodemath/warmup.tex")
    if(EXISTS "${SOURCE_ROOT}/external/stemtex/VERSION")
        file(READ "${SOURCE_ROOT}/external/stemtex/VERSION" _expected_stemtex_version)
        file(READ "${INSTALL_PREFIX}/StemTeX/runtime/VERSION" _installed_stemtex_version)
        string(STRIP "${_expected_stemtex_version}" _expected_stemtex_version)
        string(STRIP "${_installed_stemtex_version}" _installed_stemtex_version)
        if(NOT _expected_stemtex_version STREQUAL _installed_stemtex_version)
            message(FATAL_ERROR "Installed StemTeX version ${_installed_stemtex_version} does not match submodule version ${_expected_stemtex_version}.")
        endif()
    endif()
    mengshee_sync_tree("${INSTALL_PREFIX}/StemTeX" "${STAGE_ROOT}/StemTeX" "${STAGE_ROOT}")
    file(GLOB _bundled_profile_entries LIST_DIRECTORIES true "${STAGE_ROOT}/StemTeX/gui/profiles/*")
    foreach(_profile_entry IN LISTS _bundled_profile_entries)
        get_filename_component(_profile_name "${_profile_entry}" NAME)
        if(NOT _profile_name STREQUAL "unicodemath" OR NOT IS_DIRECTORY "${_profile_entry}")
            mengshee_remove_inside("${_profile_entry}" "${STAGE_ROOT}")
        endif()
    endforeach()
    mengshee_remove_inside("${STAGE_ROOT}/StemTeX/runtime/texmf-dist" "${STAGE_ROOT}")
    mengshee_remove_inside("${STAGE_ROOT}/StemTeX/runtime/texmf-var/fonts" "${STAGE_ROOT}")
    mengshee_remove_inside("${STAGE_ROOT}/StemTeX/runtime/texmf-var/cache-warmup-renders" "${STAGE_ROOT}")
    mengshee_remove_inside("${STAGE_ROOT}/StemTeX/runtime/texmf-var/cache-warmup-state" "${STAGE_ROOT}")
    file(REMOVE "${STAGE_ROOT}/StemTeX/runtime/texmf-var/xdvipdfmx-init-trace.log")
else()
    mengshee_remove_inside("${STAGE_ROOT}/StemTeX" "${STAGE_ROOT}")
    message(WARNING "StemTeX runtime was not found under ${INSTALL_PREFIX}/StemTeX.")
endif()

if(NOT SKIP_STEMTEX)
    mengshee_remove_inside("${STEMTEX_COMPONENT_STAGE_ROOT}" "${WORKSPACE_ROOT}")
    if(NOT IS_DIRECTORY "${INSTALL_PREFIX}/StemTeX/runtime/texmf-dist")
        message(FATAL_ERROR "StemTeX TeX tree was not found under ${INSTALL_PREFIX}/StemTeX/runtime/texmf-dist; the optional installer component cannot be built.")
    endif()
    mengshee_sync_tree("${INSTALL_PREFIX}/StemTeX/runtime/texmf-dist" "${STEMTEX_COMPONENT_STAGE_ROOT}/StemTeX/runtime/texmf-dist" "${STEMTEX_COMPONENT_STAGE_ROOT}")
    foreach(_required IN ITEMS
        "StemTeX/runtime/texmf-dist/web2c/texmf.cnf"
        "StemTeX/runtime/texmf-dist/tex/latex/unicode-math/unicode-math.sty"
        "StemTeX/runtime/texmf-dist/fonts/opentype/public/lm-math/latinmodern-math.otf"
    )
        mengshee_validate_file("${STEMTEX_COMPONENT_STAGE_ROOT}" "${_required}")
    endforeach()
endif()

foreach(_required IN ITEMS
    "bin/mengshee.exe"
    "bin/mengshee.ico"
    "bin/data/applications/org.jairy.mengshee.desktop"
    "bin/data/metainfo/org.jairy.mengshee.appdata.xml"
    "bin/data/icons/hicolor/256x256/apps/mengshee.png"
    "bin/data/mengshee/tools.xml"
    "bin/data/mengshee/toolsQuick.xml"
    "bin/data/mengshee/drawingtools.xml"
    "bin/data/mengshee/pics/annotation-latex-note.svg"
    "bin/data/mengshee/tessdata/eng.traineddata"
    "bin/Qt6Concurrent.dll"
    "bin/data/locale/zh_CN/LC_MESSAGES/okular.mo"
    "bin/data/locale/zh_CN/LC_MESSAGES/kconfigwidgets6.mo"
    "bin/data/locale/zh_CN/LC_MESSAGES/kxmlgui6.mo"
)
    mengshee_validate_file("${STAGE_ROOT}" "${_required}")
endforeach()

if(_stage_engine_modules)
    # Phase-2 shape: the single plugin, both engine modules, both runtimes and
    # both licenses. The legacy plugins are still required for the fallback path.
    foreach(_required IN ITEMS
        "bin/plugins/okular_generators/okularGenerator_mengshee_pdf.dll"
        "bin/plugins/mengshee_pdf/MengsheePdfEngineMuPdf.dll"
        "bin/plugins/mengshee_pdf/MengsheePdfEnginePoppler.dll"
        "bin/MengsheePdfRuntime.dll"
        "bin/poppler.dll"
        "bin/poppler-qt6.dll"
        "bin/tesseract55.dll"
        "bin/leptonica-1.87.0.dll"
        "share/poppler/cMap/Adobe-GB1/UniGB-UTF16-H"
        "share/poppler/cidToUnicode/Adobe-GB1"
        "share/licenses/mupdf/COPYING"
        "share/licenses/poppler/COPYING"
        "bin/plugins/okular_generators/okularGenerator_mupdf.dll"
        "bin/plugins/okular_generators/okularGenerator_poppler.dll"
    )
        mengshee_validate_file("${STAGE_ROOT}" "${_required}")
    endforeach()
elseif(EXISTS "${STAGE_ROOT}/bin/plugins/okular_generators/okularGenerator_mupdf.dll")
    mengshee_validate_file("${STAGE_ROOT}" "bin/MengsheePdfRuntime.dll")
    # Older install trees may still contain the former dynamically linked OCR engine.
    file(REMOVE "${STAGE_ROOT}/bin/tesseract55.dll" "${STAGE_ROOT}/bin/leptonica-1.87.0.dll")
    if(EXISTS "${STAGE_ROOT}/bin/poppler.dll" OR EXISTS "${STAGE_ROOT}/bin/plugins/okular_generators/okularGenerator_poppler.dll")
        message(FATAL_ERROR "MuPDF stage contains a stale Poppler runtime")
    endif()
    file(MAKE_DIRECTORY "${STAGE_ROOT}/share/licenses/mupdf")
    file(COPY "${SOURCE_ROOT}/external/mupdf/COPYING" DESTINATION "${STAGE_ROOT}/share/licenses/mupdf")
else()
    mengshee_validate_file("${STAGE_ROOT}" "bin/tesseract55.dll")
    mengshee_validate_file("${STAGE_ROOT}" "bin/leptonica-1.87.0.dll")
    mengshee_validate_file("${STAGE_ROOT}" "share/poppler/cMap/Adobe-GB1/UniGB-UTF16-H")
    mengshee_validate_file("${STAGE_ROOT}" "share/poppler/cidToUnicode/Adobe-GB1")
endif()

# The stage is the runtime a developer starts and the exact tree the installer
# packages, so it has to run with the rights of a normal user. A build started
# from a restricted session labels everything it creates as low integrity, and
# Windows then starts the application with reduced rights, which breaks saving
# (no writable %TEMP%) and the KIO worker launch. Restore the label here, before
# anything is packaged, and refuse to hand out a tree that would misbehave.
mengshee_prepare_run_tree("${STAGE_ROOT}")
if(NOT SKIP_STEMTEX)
    # The TeX configuration is the runtime integrity probe for this component.
    mengshee_prepare_run_tree("${STEMTEX_COMPONENT_STAGE_ROOT}" "StemTeX/runtime/texmf-dist/web2c/texmf.cnf")
endif()

if(DEFINED SKIP_INSTALLER AND SKIP_INSTALLER)
    message(STATUS "Skipping installer build.")
    message(STATUS "Mengshee developer runtime: ${STAGE_ROOT}/bin/mengshee.exe")
    return()
endif()

file(MAKE_DIRECTORY "${OUTPUT_DIR}")
mengshee_find_inno_setup(_iscc)
set(_iss "${SOURCE_ROOT}/windows-build/installer/mengshee-installer.iss")
file(REMOVE
    "${OUTPUT_DIR}/Mengshee-${VERSION}-StemTeX-Support.exe"
    "${WORKSPACE_ROOT}/dist/Mengshee-${VERSION}-StemTeX-Support.exe"
)

message(STATUS "Building installer with Inno Setup")
message(STATUS "  ISCC        : ${_iscc}")
message(STATUS "  Script      : ${_iss}")

if(SKIP_STEMTEX)
    set(_skip_stemtex 1)
else()
    set(_skip_stemtex 0)
endif()
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env
        "MENGSHEE_STAGE=${STAGE_ROOT}"
        "MENGSHEE_SKIP_STEMTEX=${_skip_stemtex}"
        "MENGSHEE_STEMTEX_SUPPORT_STAGE=${STEMTEX_COMPONENT_STAGE_ROOT}"
        "MENGSHEE_OUTPUT=${OUTPUT_DIR}"
        "MENGSHEE_VERSION=${VERSION}"
        "MENGSHEE_FILE_VERSION=${FILE_VERSION}"
        "${_iscc}" "${_iss}"
    RESULT_VARIABLE _iscc_result
)
if(NOT _iscc_result EQUAL 0)
    message(FATAL_ERROR "Inno Setup failed with exit code ${_iscc_result}")
endif()

# The installer is an executable that is handed out, so it needs the same normal
# label as the trees it was built from. Run without one, Setup.exe itself starts
# at reduced integrity and fails immediately with "Setup was unable to create the
# directory ...\Temp\is-XXXX.tmp. Error 5: Access denied".
mengshee_prepare_run_tree("${OUTPUT_DIR}" "Mengshee-${VERSION}-Setup.exe")
