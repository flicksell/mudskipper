cmake_minimum_required(VERSION 3.28)
project(store_own_module LANGUAGES NONE)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
# As SFML: its own FindVorbis.cmake defines Ogg::ogg, so the hook does not load it first.
find_package(Vorbis REQUIRED)
message(STATUS "R Vorbis=${Vorbis_FOUND} module=${VORBIS_FROM_MODULE}")
# An entry built against nothing: its own module still answers.
find_package(Shaper REQUIRED)
message(STATUS "R Shaper=${Shaper_FOUND} module=${SHAPER_FROM_MODULE}")
# Ogg's own config file, after the module defined its target.
find_package(Ogg REQUIRED)
message(STATUS "R Ogg=${Ogg_FOUND}")
