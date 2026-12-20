# As i2pd: policies older than CMP0167, which removes CMake's FindBoost. The store's Boost is
# looked up by its config file, as CMake looks it up under the hook's policies.
cmake_minimum_required(VERSION 3.22)
project(store_removed_module LANGUAGES NONE)
find_package(Boost REQUIRED COMPONENTS atomic)
message(STATUS "R Boost_FOUND=${Boost_FOUND} atomic=${Boost_atomic_FOUND}")
