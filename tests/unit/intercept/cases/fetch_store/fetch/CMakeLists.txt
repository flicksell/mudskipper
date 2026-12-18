include(FetchContent)
FetchContent_Declare(alpha_lib GIT_REPOSITORY git@github.com:Example/Alpha.git GIT_TAG v1)
FetchContent_MakeAvailable(alpha_lib)
message(STATUS "R alpha_lib_SOURCE_DIR=${alpha_lib_SOURCE_DIR}")
# Declared without a URL: answered by name.
FetchContent_Declare(Base GIT_TAG v1)
FetchContent_MakeAvailable(Base)
message(STATUS "R base_SOURCE_DIR=${base_SOURCE_DIR}")
