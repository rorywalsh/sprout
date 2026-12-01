# Copies the extension into REAPER's UserPlugins directory after a build.
#
# Invoked from CMake with -DSOURCE=<artifact> -DDEST=<plugin path>. A locked file
# (REAPER running on Windows) is a warning rather than a failed build.

if(NOT DEFINED SOURCE OR NOT DEFINED DEST)
  message(FATAL_ERROR "InstallPlugin.cmake needs SOURCE and DEST")
endif()

get_filename_component(destination_dir "${DEST}" DIRECTORY)
file(MAKE_DIRECTORY "${destination_dir}")

execute_process(
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SOURCE}" "${DEST}"
  RESULT_VARIABLE result
  OUTPUT_QUIET
  ERROR_VARIABLE error
)

if(NOT result EQUAL 0)
  message(WARNING
    "Sprout: could not update ${DEST}. Close REAPER and rebuild, or set "
    "-DSPROUT_REAPER_USER_PLUGINS= to disable installation. ${error}")
else()
  message(STATUS "Sprout: installed ${DEST}")
endif()
