cmake_minimum_required(VERSION 3.28)
project(fetch_store LANGUAGES NONE)
# Siblings: what fetch/ makes available must be visible in use/.
add_subdirectory(fetch)
add_subdirectory(use)
