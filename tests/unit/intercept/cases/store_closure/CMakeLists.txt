cmake_minimum_required(VERSION 3.28)
project(store_closure LANGUAGES NONE)
# Siblings: targets one of them loads are not visible in the other.
add_subdirectory(nested)
add_subdirectory(closure)
