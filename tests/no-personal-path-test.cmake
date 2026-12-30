# Un chemin comme C:/Users/nom dans la DLL révélerait le nom de la personne qui l'a construite.
file(STRINGS "${PLUGIN_DLL}" paths REGEX "[A-Za-z]:[\\/][Uu]sers[\\/]")
if(paths)
  list(LENGTH paths count)
  message(FATAL_ERROR "La DLL contient ${count} chemins personnels.")
endif()
