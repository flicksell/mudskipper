cmake_minimum_required(VERSION 3.16)
project(gen_vars VERSION 1.0.0 LANGUAGES CXX)

# Headers only, with a config file that sets variables and defines no target.
include(GNUInstallDirs)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES cmake/GenVarsConfig.cmake DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/GenVars)
