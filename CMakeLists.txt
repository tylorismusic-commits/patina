cmake_minimum_required(VERSION 3.16)
# The wrappers take their bundle version from PROJECT_VERSION and the plug-in
# reports src/version.hpp, so read the header here and keep one source of
# truth.  A hard-coded project version left the AU/VST3 announcing the previous
# release after a bump, which is also what makes a host keep its cached copy.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/src/version.hpp" _suite_version_line
     REGEX "(kVersion[ \t]*=[ \t]*\"|_VERSION[ \t]+\")")
string(REGEX MATCH "([0-9]+)\\.([0-9]+)\\.([0-9]+)" _suite_version
       "${_suite_version_line}")
if(NOT _suite_version)
  message(FATAL_ERROR "could not read the version from src/version.hpp")
endif()
project(patina VERSION ${CMAKE_MATCH_1}.${CMAKE_MATCH_2}.${CMAKE_MATCH_3} LANGUAGES CXX)


set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
include(GNUInstallDirs)

set(CLAP_DIR "${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_LIBDIR}/clap"
    CACHE PATH "Directory where CLAP bundles are installed")
set(LV2_DIR "${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_LIBDIR}/lv2"
    CACHE PATH "Directory where LV2 bundles are installed")

find_package(PkgConfig REQUIRED)
find_package(Threads REQUIRED)
pkg_check_modules(CAIRO REQUIRED IMPORTED_TARGET cairo)
pkg_check_modules(FREETYPE REQUIRED IMPORTED_TARGET freetype2)
# The editor host is X11 today.  macOS builds the portable targets (DSP,
# LV2, panel, tests) until the Cocoa view lands, so X11 stays optional.
option(SUITE_NO_X11 "Skip X11 editor targets (portable subset)" OFF)
if(APPLE OR SUITE_NO_X11)
  set(SUITE_X11 OFF)
else()
  pkg_check_modules(X11 REQUIRED IMPORTED_TARGET x11)
  set(SUITE_X11 ON)
endif()
pkg_check_modules(LV2 REQUIRED IMPORTED_TARGET lv2)
pkg_check_modules(LILV QUIET IMPORTED_TARGET lilv-0)

set(HEARTH_DSP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/hearth-dsp"
    CACHE PATH "Path to the hearth-dsp checkout")
if(NOT EXISTS "${HEARTH_DSP_DIR}/include/hdsp/hdsp.hpp")
  message(FATAL_ERROR "hearth-dsp not found at ${HEARTH_DSP_DIR}")
endif()
include_directories("${CMAKE_CURRENT_SOURCE_DIR}/src"
                    "${HEARTH_DSP_DIR}/include")

enable_testing()

add_library(patina_ui src/ui/panel.cpp)
target_link_libraries(patina_ui PUBLIC PkgConfig::CAIRO PkgConfig::FREETYPE)
target_compile_features(patina_ui PUBLIC cxx_std_17)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(patina_ui PRIVATE -Wall -Wextra)
endif()

add_executable(patina_preview test/ui_preview.cpp)
target_link_libraries(patina_preview PRIVATE patina_ui)
target_compile_features(patina_preview PRIVATE cxx_std_17)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(patina_preview PRIVATE -Wall -Wextra)
endif()

# ---------------------------------------------------------------------------
# CLAP plugin: five saturation models, one cairo editor (X11 on Linux, Cocoa
# on macOS).
# ---------------------------------------------------------------------------
set(PATINA_RESOURCE_FILES
  "${CMAKE_SOURCE_DIR}/assets/fonts/Jost-ExtraBold.ttf"
  "${CMAKE_SOURCE_DIR}/assets/fonts/OFL.txt")

if(APPLE)
enable_language(OBJCXX)
add_library(patina MODULE
  src/clap/patina_clap.cpp
  src/ui/panel.cpp
  src/ui/cocoa_view.mm)
target_include_directories(patina PRIVATE
  "${CMAKE_SOURCE_DIR}/src"
  "${CMAKE_SOURCE_DIR}/third_party/clap/include"
  ${CAIRO_INCLUDE_DIRS})
target_compile_definitions(patina PRIVATE SUITE_MACOS_COCOA=1)
target_compile_options(patina PRIVATE -fobjc-arc)
target_link_libraries(patina PRIVATE
  PkgConfig::CAIRO PkgConfig::FREETYPE
  "-framework Cocoa" "-framework CoreGraphics" "-framework QuartzCore"
  Threads::Threads ${CMAKE_DL_LIBS})
target_compile_features(patina PRIVATE cxx_std_17)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(patina PRIVATE -Wall -Wextra -fvisibility=hidden)
endif()
set_target_properties(patina PROPERTIES
  PREFIX ""
  OUTPUT_NAME "Patina"
  SUFFIX ".dylib"
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/macos")

set(PATINA_CLAP_BUNDLE "${CMAKE_BINARY_DIR}/clap/Patina.clap")
find_program(DYLIBBUNDLER dylibbundler)
add_custom_target(patina_bundle ALL
  COMMAND ${CMAKE_COMMAND} -E remove_directory "${PATINA_CLAP_BUNDLE}"
  COMMAND ${CMAKE_COMMAND} -E make_directory
          "${PATINA_CLAP_BUNDLE}/Contents/MacOS"
  COMMAND ${CMAKE_COMMAND} -E copy
          "$<TARGET_FILE:patina>"
          "${PATINA_CLAP_BUNDLE}/Contents/MacOS/Patina"
  COMMAND ${CMAKE_COMMAND} -E copy
          "${CMAKE_SOURCE_DIR}/packaging/macos/Info.plist"
          "${PATINA_CLAP_BUNDLE}/Contents/Info.plist"
  COMMAND ${CMAKE_COMMAND} -E make_directory
          "${PATINA_CLAP_BUNDLE}/Contents/Resources/Patina.resources"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${PATINA_RESOURCE_FILES}
          "${PATINA_CLAP_BUNDLE}/Contents/Resources/Patina.resources/"
  DEPENDS patina ${PATINA_RESOURCE_FILES})
if(DYLIBBUNDLER)
  add_custom_command(TARGET patina_bundle POST_BUILD
    COMMAND "${DYLIBBUNDLER}" -od -b
            -x "${PATINA_CLAP_BUNDLE}/Contents/MacOS/Patina"
            -d "${PATINA_CLAP_BUNDLE}/Contents/Frameworks"
            -p "@loader_path/../Frameworks")
endif()
# ---------------------------------------------------------------------------
# VST3 and AUv2 projections of the same CLAP (clap-wrapper)
#
# Both wrappers load the .clap we just built from their own Contents/PlugIns,
# so the bundles stay self-contained: no copy of the plug-in has to be
# installed for the wrapper to work.
# ---------------------------------------------------------------------------
set(CLAP_WRAPPER_DOWNLOAD_DEPENDENCIES ON)
add_subdirectory(third_party/clap-wrapper EXCLUDE_FROM_ALL)

set(PATINA_VST3_BUNDLE "${CMAKE_BINARY_DIR}/vst3/Patina.vst3")
set(PATINA_AUV2_BUNDLE "${CMAKE_BINARY_DIR}/au/Patina.component")

add_library(patina_vst3 MODULE)
add_dependencies(patina_vst3 patina_bundle)
target_add_vst3_wrapper(TARGET patina_vst3
  OUTPUT_NAME "Patina"
  BUNDLE_IDENTIFIER "com.tylorismusic.patina"
  BUNDLE_VERSION "${PROJECT_VERSION}"
  ASSET_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/vst3"
  MACOS_EMBEDDED_CLAP_LOCATION "${PATINA_CLAP_BUNDLE}")

add_library(patina_auv2 MODULE)
add_dependencies(patina_auv2 patina_bundle)
target_add_auv2_wrapper(TARGET patina_auv2
  OUTPUT_NAME "Patina"
  BUNDLE_IDENTIFIER "com.tylorismusic.patina"
  BUNDLE_VERSION "${PROJECT_VERSION}"
  MANUFACTURER_NAME "tylorismusic"
  MANUFACTURER_CODE "Tylr"
  SUBTYPE_CODE "Ptna"
  INSTRUMENT_TYPE "aufx"
  MACOS_EMBEDDED_CLAP_LOCATION "${PATINA_CLAP_BUNDLE}")
# The AUv2 build helper loads the CLAP bundle to read its metadata, and
# clap-wrapper only orders it after the CLAP library -- not after our bundle
# target, whose POST_BUILD runs dylibbundler over the same bundle.  Without
# this the helper can dlopen a bundle that is being rewritten (SIGSEGV).
add_dependencies(patina_auv2-build-helper patina_bundle)
set_target_properties(patina_auv2 PROPERTIES
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/au")

# The wrapper generates Contents/Info.plist with its AudioComponents entry at
# build time and copies it PRE_BUILD, but CMake writes its own default bundle
# plist when the wrapper links -- and only then.  A build where the CLAP
# changed but the wrapper did not relink kept whatever plist happened to be
# there, which is how a component ends up registered nowhere.  An always-run
# target installs the generated plist after every build; the signing targets
# depend on it, so the signature covers it.
add_custom_target(patina_auv2_plist ALL
  COMMAND ${CMAKE_COMMAND} -E copy
          "${CMAKE_BINARY_DIR}/patina_auv2-build-helper-output/auv2_Info.plist"
          "$<TARGET_BUNDLE_DIR:patina_auv2>/Contents/Info.plist"
  COMMENT "Installing the generated AUv2 Info.plist"
  DEPENDS patina_auv2)

# Embedding the CLAP happens PRE_BUILD, which invalidates any signature the
# wrapper had, so re-sign the finished bundles.
find_program(CODESIGN codesign)
if(CODESIGN)
  add_custom_target(patina_vst3_sign ALL
    COMMAND "${CODESIGN}" --force --deep --sign - "${PATINA_VST3_BUNDLE}"
    COMMENT "Ad-hoc signing ${PATINA_VST3_BUNDLE}"
    DEPENDS patina_vst3
    VERBATIM)
  add_custom_target(patina_auv2_sign ALL
    COMMAND "${CODESIGN}" --force --deep --sign - "${PATINA_AUV2_BUNDLE}"
    COMMENT "Ad-hoc signing ${PATINA_AUV2_BUNDLE}"
    DEPENDS patina_auv2
    VERBATIM)
  add_dependencies(patina_auv2_sign patina_auv2_plist)

# clap-wrapper embeds the CLAP and reads its metadata in PRE_BUILD steps, and
# add_dependencies only *orders* the build -- it does not re-link the wrapper
# when the CLAP changes.  A build that changed only the CLAP therefore kept the
# previously embedded copy: the .clap was new but the AU/VST3 still loaded the
# old plug-in (and reported the old version).  Touching a source that both
# wrappers compile forces a re-link, which re-runs the embed and the metadata
# helper.  The cost is one small compile and link per build.
file(WRITE "${CMAKE_BINARY_DIR}/wrapper_stamp.cpp" "// wrapper build stamp\n")
add_custom_target(patina_wrapper_stamp ALL
  COMMAND ${CMAKE_COMMAND} -E touch "${CMAKE_BINARY_DIR}/wrapper_stamp.cpp"
  COMMENT "Stamping the wrapper rebuild")
foreach(_wrapper patina_vst3 patina_auv2)
  target_sources(${_wrapper} PRIVATE "${CMAKE_BINARY_DIR}/wrapper_stamp.cpp")
  add_dependencies(${_wrapper} patina_wrapper_stamp)
endforeach()
endif()

install(DIRECTORY "${PATINA_CLAP_BUNDLE}" DESTINATION "${CLAP_DIR}")
elseif(SUITE_X11)
add_library(patina MODULE
  src/clap/patina_clap.cpp
  src/ui/panel.cpp)
target_include_directories(patina PRIVATE
  "${CMAKE_SOURCE_DIR}/src"
  "${CMAKE_SOURCE_DIR}/third_party/clap/include")
target_link_libraries(patina PRIVATE
  PkgConfig::CAIRO PkgConfig::FREETYPE PkgConfig::X11
  Threads::Threads ${CMAKE_DL_LIBS})
target_compile_features(patina PRIVATE cxx_std_17)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(patina PRIVATE -Wall -Wextra -fvisibility=hidden)
endif()
set_target_properties(patina PROPERTIES
  PREFIX ""
  OUTPUT_NAME "Patina"
  SUFFIX ".clap"
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/clap")

add_custom_target(patina_bundle ALL
  COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/clap/Patina.resources"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${PATINA_RESOURCE_FILES}
          "${CMAKE_BINARY_DIR}/clap/Patina.resources/"
  DEPENDS patina ${PATINA_RESOURCE_FILES})

install(TARGETS patina LIBRARY DESTINATION "${CLAP_DIR}")
install(FILES ${PATINA_RESOURCE_FILES}
        DESTINATION "${CLAP_DIR}/Patina.resources")
endif()  # APPLE / SUITE_X11

# Release tarballs: CLAP, LV2, and a combined Linux bundle.
if(SUITE_X11)
add_custom_target(dist-clap
  COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/dist"
  COMMAND ${CMAKE_COMMAND} -E tar czf
          "${CMAKE_BINARY_DIR}/dist/Patina-${PROJECT_VERSION}-clap.tar.gz"
          Patina.clap Patina.resources
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/clap"
  DEPENDS patina_bundle
  COMMENT "Packing Patina-${PROJECT_VERSION} CLAP")
endif()  # SUITE_X11

add_custom_target(dist-lv2
  COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/dist"
  COMMAND ${CMAKE_COMMAND} -E tar czf
          "${CMAKE_BINARY_DIR}/dist/patina-${PROJECT_VERSION}-lv2.tar.gz"
          patina.lv2
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/lv2"
  DEPENDS patina_lv2_bundle
  COMMENT "Packing Patina-${PROJECT_VERSION} LV2")

if(SUITE_X11)
add_custom_target(dist
  COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/dist"
  COMMAND ${CMAKE_COMMAND} -E tar czf
          "${CMAKE_BINARY_DIR}/dist/patina-${PROJECT_VERSION}-linux-x86_64.tar.gz"
          clap/Patina.clap clap/Patina.resources lv2/patina.lv2
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
  DEPENDS patina_bundle patina_lv2_bundle
  COMMENT "Packing Patina-${PROJECT_VERSION} Linux bundle")
endif()  # SUITE_X11

find_library(XTST_LIBRARY Xtst)
find_program(XVFB_RUN xvfb-run)
if(SUITE_X11)
add_executable(patina_clap_host_test test/clap_host_test.cpp)
target_include_directories(patina_clap_host_test PRIVATE
  "${CMAKE_SOURCE_DIR}/src" "${CMAKE_SOURCE_DIR}/third_party/clap/include")
target_link_libraries(patina_clap_host_test PRIVATE PkgConfig::X11 ${CMAKE_DL_LIBS})
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(patina_clap_host_test PRIVATE -Wall -Wextra)
endif()
if(XTST_LIBRARY)
  target_link_libraries(patina_clap_host_test PRIVATE ${XTST_LIBRARY})
else()
  message(WARNING "libXtst not found: the UI drag test will be skipped")
endif()
add_dependencies(patina_clap_host_test patina_bundle)
if(XVFB_RUN)
  add_test(NAME patina_clap_host
    COMMAND "${XVFB_RUN}" -a -s "-screen 0 1600x1000x24"
      "$<TARGET_FILE:patina_clap_host_test>" "${CMAKE_BINARY_DIR}/clap/Patina.clap")
else()
  add_test(NAME patina_clap_host
    COMMAND patina_clap_host_test "${CMAKE_BINARY_DIR}/clap/Patina.clap")
endif()
endif()  # SUITE_X11

# ---------------------------------------------------------------------------
# LV2 build: same DSP and panel as CLAP, plus the LV2 UI and generated TTL.
# ---------------------------------------------------------------------------
set(LV2_BUNDLE_DIR "${CMAKE_BINARY_DIR}/lv2/patina.lv2")

add_library(patina_lv2 MODULE src/patina_lv2.cpp)
target_include_directories(patina_lv2 PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(patina_lv2 PRIVATE PkgConfig::LV2)
target_compile_features(patina_lv2 PRIVATE cxx_std_17)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(patina_lv2 PRIVATE -Wall -Wextra -fvisibility=hidden)
endif()
set_target_properties(patina_lv2 PROPERTIES
  PREFIX ""
  OUTPUT_NAME "patina"
  LIBRARY_OUTPUT_DIRECTORY "${LV2_BUNDLE_DIR}")

if(SUITE_X11)
add_library(patina_lv2_ui MODULE src/ui/lv2_ui.cpp src/ui/panel.cpp)
target_include_directories(patina_lv2_ui PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(patina_lv2_ui PRIVATE
  PkgConfig::CAIRO PkgConfig::FREETYPE PkgConfig::X11 PkgConfig::LV2
  Threads::Threads)
target_compile_features(patina_lv2_ui PRIVATE cxx_std_17)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(patina_lv2_ui PRIVATE -Wall -Wextra -fvisibility=hidden)
endif()
set_target_properties(patina_lv2_ui PROPERTIES
  PREFIX ""
  OUTPUT_NAME "patina_ui"
  LIBRARY_OUTPUT_DIRECTORY "${LV2_BUNDLE_DIR}")
endif()  # SUITE_X11

add_custom_target(patina_lv2_bundle ALL
  COMMAND ${CMAKE_COMMAND} -E make_directory "${LV2_BUNDLE_DIR}"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${CMAKE_SOURCE_DIR}/lv2/manifest.ttl"
          "${CMAKE_SOURCE_DIR}/lv2/patina.ttl"
          "${CMAKE_SOURCE_DIR}/lv2/presets.ttl"
          "${CMAKE_SOURCE_DIR}/assets/fonts/Jost-ExtraBold.ttf"
          "${CMAKE_SOURCE_DIR}/assets/fonts/OFL.txt"
          "${LV2_BUNDLE_DIR}/"
  DEPENDS patina_lv2)
if(SUITE_X11)
  add_dependencies(patina_lv2_bundle patina_lv2_ui)
endif()

install(TARGETS patina_lv2
        LIBRARY DESTINATION "${LV2_DIR}/patina.lv2")
if(SUITE_X11)
  install(TARGETS patina_lv2_ui
          LIBRARY DESTINATION "${LV2_DIR}/patina.lv2")
endif()
install(FILES
  lv2/manifest.ttl
  lv2/patina.ttl
  lv2/presets.ttl
  assets/fonts/Jost-ExtraBold.ttf
  assets/fonts/OFL.txt
  DESTINATION "${LV2_DIR}/patina.lv2")

# ---------------------------------------------------------------------------
# Metadata generator: emits lv2/*.ttl from src/params.hpp and src/presets.hpp.
# The test fails if the committed TTL files are stale.
# ---------------------------------------------------------------------------
add_executable(patina_ttl_gen tools/gen_ttl.cpp)
target_include_directories(patina_ttl_gen PRIVATE "${CMAKE_SOURCE_DIR}/src")
target_compile_features(patina_ttl_gen PRIVATE cxx_std_17)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(patina_ttl_gen PRIVATE -Wall -Wextra)
endif()
add_test(NAME patina_ttl
  COMMAND patina_ttl_gen --check --root "${CMAKE_SOURCE_DIR}")

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
add_executable(patina_dsp_test test/test_saturation.cpp)
target_compile_features(patina_dsp_test PRIVATE cxx_std_17)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(patina_dsp_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME patina_dsp COMMAND patina_dsp_test)

add_executable(patina_panel_test test/test_panel.cpp)
target_link_libraries(patina_panel_test PRIVATE patina_ui)
target_compile_features(patina_panel_test PRIVATE cxx_std_17)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(patina_panel_test PRIVATE -Wall -Wextra)
endif()
add_test(NAME patina_panel COMMAND patina_panel_test)

if(LILV_FOUND)
  add_executable(patina_lv2_host_test test/lv2_host_test.cpp)
  target_include_directories(patina_lv2_host_test PRIVATE
    "${CMAKE_SOURCE_DIR}/src" ${PKG_CONFIG_LV2_INCLUDE_DIRS})
  target_link_libraries(patina_lv2_host_test PRIVATE PkgConfig::LILV)
  target_compile_features(patina_lv2_host_test PRIVATE cxx_std_17)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(patina_lv2_host_test PRIVATE -Wall -Wextra)
  endif()
  add_dependencies(patina_lv2_host_test patina_lv2_bundle)
  add_test(NAME patina_lv2_host
    COMMAND patina_lv2_host_test "${LV2_BUNDLE_DIR}")
endif()

if(SUITE_X11)
add_executable(patina_lv2_ui_host_test test/lv2_ui_host_test.cpp)
target_include_directories(patina_lv2_ui_host_test PRIVATE
  "${CMAKE_SOURCE_DIR}/src" ${PKG_CONFIG_LV2_INCLUDE_DIRS})
target_link_libraries(patina_lv2_ui_host_test PRIVATE PkgConfig::X11 ${CMAKE_DL_LIBS})
target_compile_features(patina_lv2_ui_host_test PRIVATE cxx_std_17)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(patina_lv2_ui_host_test PRIVATE -Wall -Wextra)
endif()
add_dependencies(patina_lv2_ui_host_test patina_lv2_bundle)
if(XVFB_RUN)
  add_test(NAME patina_lv2_ui_host
    COMMAND "${XVFB_RUN}" -a -s "-screen 0 1600x1000x24"
      "$<TARGET_FILE:patina_lv2_ui_host_test>" "${LV2_BUNDLE_DIR}")
else()
  add_test(NAME patina_lv2_ui_host
    COMMAND patina_lv2_ui_host_test "${LV2_BUNDLE_DIR}")
endif()
endif()  # SUITE_X11
