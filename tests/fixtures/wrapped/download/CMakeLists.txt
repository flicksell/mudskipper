# Ogre's configure downloads its dependencies with no hash; this is the smallest that fails the
# same way (docs/notes/wrapped-projects.md, problem 4). The port has nothing listening.
cmake_minimum_required(VERSION 3.20)
project(download C)
file(DOWNLOAD http://127.0.0.1:9/pugixml-1.15.tar.gz
     ${CMAKE_BINARY_DIR}/pugixml.tar.gz STATUS status)
list(GET status 0 code)
if(NOT code EQUAL 0)
  message(FATAL_ERROR "Downloading pugixml failed: ${status}")
endif()
