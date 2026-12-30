cmake_minimum_required(VERSION 3.28...3.30)

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/common/bootstrap.cmake" NO_POLICY_SCOPE)

project(${_name} VERSION ${_version})

include(compilerconfig)
include(defaults)
include(helpers)

# Sinon la DLL publiée contiendrait le chemin du projet, donc le nom d'utilisateur Windows.
cmake_path(NATIVE_PATH CMAKE_SOURCE_DIR _source_dir)
add_compile_options("/d1trimfile:${_source_dir}\\")

include(FetchContent)
FetchContent_Declare(
  opus
  URL https://downloads.xiph.org/releases/opus/opus-1.5.2.tar.gz
  URL_HASH SHA256=65c1d2f78b9f2fb20082c38cbe47c951ad5839345876e46941612ee87f9a7ce1
  EXCLUDE_FROM_ALL
  SYSTEM
)
# Sans ses propres tests.
set(BUILD_TESTING OFF)
FetchContent_MakeAvailable(opus)
unset(BUILD_TESTING)
find_package(CURL REQUIRED)

# Tout ce qui ne dépend pas d'OBS, pour pouvoir le tester sans lui.
add_library(
  streammix-core
  STATIC
  src/http-transport.cpp
  src/http-transport.hpp
  src/publisher.cpp
  src/publisher.hpp
  src/segmenter.cpp
  src/segmenter.hpp
  src/track-list.cpp
  src/track-list.hpp
)
target_link_libraries(streammix-core PUBLIC Opus::opus CURL::libcurl)
target_include_directories(streammix-core PUBLIC src)
target_compile_features(streammix-core PUBLIC cxx_std_17)

add_library(${CMAKE_PROJECT_NAME} MODULE)
find_package(libobs REQUIRED)
find_package(obs-frontend-api REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Widgets)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::libobs OBS::obs-frontend-api Qt6::Widgets streammix-core)
target_sources(
  ${CMAKE_PROJECT_NAME}
  PRIVATE
  src/capture.cpp
  src/capture.hpp
  src/plugin-main.cpp
  src/session.cpp
  src/session.hpp
  src/settings-dialog.cpp
  src/settings-dialog.hpp
  src/settings.cpp
  src/settings.hpp
)
set(STREAMMIX_SERVER_URL "http://localhost:8787" CACHE STRING "Adresse du serveur StreamMix")
target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE STREAMMIX_SERVER_URL="${STREAMMIX_SERVER_URL}")
set_target_properties_plugin(${CMAKE_PROJECT_NAME} PROPERTIES OUTPUT_NAME ${_name})
target_link_options(${CMAKE_PROJECT_NAME} PRIVATE /PDBALTPATH:${_name}.pdb)

# Installateur, si Inno Setup 6 est présent.
find_program(
  INNO_SETUP
  ISCC
  PATHS "$ENV{LOCALAPPDATA}/Programs/Inno Setup 6" "$ENV{ProgramFiles\(x86\)}/Inno Setup 6"
)
if(INNO_SETUP)
  set(INSTALLER "${CMAKE_CURRENT_BINARY_DIR}/installer/StreamMix-Setup.exe")
  add_custom_command(
    OUTPUT "${INSTALLER}"
    COMMAND
      "${INNO_SETUP}" /Qp "/DPluginDll=$<TARGET_FILE:${CMAKE_PROJECT_NAME}>"
      "/DOpusLicense=${opus_SOURCE_DIR}/COPYING" "/DOutputDir=${CMAKE_CURRENT_BINARY_DIR}/installer"
      "${CMAKE_CURRENT_SOURCE_DIR}/installer/streammix.iss"
    DEPENDS
      ${CMAKE_PROJECT_NAME}
      installer/streammix.iss
      installer/streammix.ico
      installer/streammix.png
      LICENSE
    VERBATIM
  )
  add_custom_target(installer ALL DEPENDS "${INSTALLER}")
endif()

include(CTest)
if(BUILD_TESTING)
  FetchContent_Declare(
    Catch2
    URL https://github.com/catchorg/Catch2/archive/refs/tags/v3.16.1.tar.gz
    SYSTEM
  )
  FetchContent_MakeAvailable(Catch2)
  list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
  include(Catch)

  add_executable(
    streammix-tests
    tests/publisher-test.cpp
    tests/segmenter-test.cpp
    tests/track-list-test.cpp
  )
  target_link_libraries(streammix-tests PRIVATE streammix-core Catch2::Catch2WithMain)
  # Avec UNICODE, Catch2 fournit wmain au lieu de main.
  target_link_options(streammix-tests PRIVATE /ENTRY:wmainCRTStartup)
  catch_discover_tests(streammix-tests)

  add_test(
    NAME no-personal-path
    COMMAND
      "${CMAKE_COMMAND}" "-DPLUGIN_DLL=$<TARGET_FILE:${CMAKE_PROJECT_NAME}>" -P
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/no-personal-path-test.cmake"
  )

  if(INNO_SETUP)
    add_test(
      NAME installer
      COMMAND
        "${CMAKE_COMMAND}" "-DSETUP=${INSTALLER}" "-DPLUGIN_DLL=$<TARGET_FILE:${CMAKE_PROJECT_NAME}>"
        "-DTARGET_DIR=${CMAKE_CURRENT_BINARY_DIR}/installer-test" -P
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/installer-test.cmake"
    )
    set_tests_properties(installer PROPERTIES TIMEOUT 60)
  endif()

  # Fenêtre testée avec Qt seul, sans OBS.
  add_executable(streammix-dialog-test tests/settings-dialog-test.cpp src/settings-dialog.cpp)
  target_link_libraries(streammix-dialog-test PRIVATE streammix-core Qt6::Widgets Catch2::Catch2)
  add_test(NAME settings-dialog COMMAND streammix-dialog-test)
  set_tests_properties(
    settings-dialog
    PROPERTIES
      TIMEOUT 60
      ENVIRONMENT "QT_PLUGIN_PATH=$<TARGET_FILE_DIR:Qt6::Core>/../plugins"
      ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
  )

  # Capture testée avec le vrai moteur d'OBS, si OBS est installé.
  set(OBS_INSTALL_DIR "C:/Program Files/obs-studio" CACHE PATH "OBS utilisé par les tests")
  if(EXISTS "${OBS_INSTALL_DIR}/bin/64bit/obs.dll")
    add_executable(
      streammix-capture-test
      tests/capture-test.cpp
      tests/settings-test.cpp
      src/capture.cpp
      src/settings.cpp
    )
    target_link_libraries(
      streammix-capture-test
      PRIVATE streammix-core plugin-support OBS::libobs Catch2::Catch2
    )
    target_compile_definitions(
      streammix-capture-test
      PRIVATE OBS_BIN_DIR="${OBS_INSTALL_DIR}/bin/64bit"
    )
    foreach(rate 48000 44100)
      add_test(
        NAME capture-${rate}
        COMMAND streammix-capture-test
        WORKING_DIRECTORY "${OBS_INSTALL_DIR}/bin/64bit"
      )
      set_tests_properties(
        capture-${rate}
        PROPERTIES
          TIMEOUT 60
          ENVIRONMENT "STREAMMIX_RATE=${rate}"
          ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${OBS_INSTALL_DIR}/bin/64bit"
      )
    endforeach()
  endif()
endif()
