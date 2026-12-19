cmake_minimum_required(VERSION 3.28)
project(store_nested_config LANGUAGES NONE)
# Shaped like Qt: Qt6Core's config file looks WrapZLIB up through a Find module of its own, which
# looks up Qt6BundledZLIB, a config package installed beside it that cannot be loaded alone.
find_package(Qt6Core REQUIRED)
message(STATUS "R Qt6Core_FOUND=${Qt6Core_FOUND}")
message(STATUS "R WrapZLIB_FOUND=${WrapZLIB_FOUND}")
message(STATUS "R Qt6BundledZLIB_FOUND=${Qt6BundledZLIB_FOUND}")
message(STATUS "R Qt6Tools_FOUND=${Qt6Tools_FOUND}")
message(STATUS "R Qt6Escape_FOUND=${Qt6Escape_FOUND}")
message(STATUS "R Qt6Decoy_FOUND=${Qt6Decoy_FOUND} ${Qt6Decoy_WHERE}")
if(TARGET Qt6::BundledZLIB)
  message(STATUS "R bundled=yes")
endif()
# Once the entry is loaded, the same config package is not offered to the project.
unset(Qt6BundledZLIB_FOUND)
find_package(Qt6BundledZLIB QUIET PATHS "${Qt6Core_DIR}/..")
message(STATUS "R top Qt6BundledZLIB_FOUND=${Qt6BundledZLIB_FOUND}")
