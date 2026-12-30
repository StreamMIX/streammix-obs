# Installe puis désinstalle le plugin dans un dossier temporaire, sans droits administrateur.
set(silent /VERYSILENT /SUPPRESSMSGBOXES /NORESTART)
file(REMOVE_RECURSE "${TARGET_DIR}")
cmake_path(NATIVE_PATH TARGET_DIR native_dir)

# Deux fois : la seconde installation est une mise à jour.
foreach(run 1 2)
  execute_process(
    COMMAND "${SETUP}" ${silent} /CURRENTUSER "/DIR=${native_dir}"
    COMMAND_ERROR_IS_FATAL ANY
  )
  file(SHA256 "${PLUGIN_DLL}" expected)
  file(SHA256 "${TARGET_DIR}/bin/64bit/streammix.dll" installed)
  if(NOT installed STREQUAL expected)
    message(FATAL_ERROR "Le plugin installé n'est pas celui qui a été compilé.")
  endif()
endforeach()
foreach(license LICENSE.txt LICENSE-opus.txt)
  if(NOT EXISTS "${TARGET_DIR}/${license}")
    message(FATAL_ERROR "Licence absente : ${license}")
  endif()
endforeach()

execute_process(COMMAND "${TARGET_DIR}/unins000.exe" ${silent} COMMAND_ERROR_IS_FATAL ANY)
# Le désinstallateur se termine juste avant de s'effacer lui-même.
foreach(attempt RANGE 50)
  if(NOT EXISTS "${TARGET_DIR}")
    return()
  endif()
  execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 0.1)
endforeach()
message(FATAL_ERROR "La désinstallation laisse des fichiers dans ${TARGET_DIR}.")
