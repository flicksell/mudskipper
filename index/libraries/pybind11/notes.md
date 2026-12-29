## Use it

`mud add pybind11` alone does not build: pybind11's CMake package is made for one Python and takes that Python's development files from the machine, and `mud` has none to give. Write this into `mud.toml` instead, which asks for the headers alone and lets your project use the machine's Python:

```toml
[cmake]
root = "CMakeLists.txt"
from-machine = ["Python"]

[dependencies]
pybind11 = { find-variables = { PYBIND11_NOPYTHON = true } }
```

Your `CMakeLists.txt` then finds Python itself, and links the headers and what it needs of Python:

```cmake
find_package(Python REQUIRED COMPONENTS Interpreter Development)
find_package(pybind11 CONFIG REQUIRED)

python_add_library(my_module MODULE my_module.cpp)
target_link_libraries(my_module PRIVATE pybind11::headers)
```

## Warnings

- **There is no `pybind11_add_module` this way.** A project that calls it can declare pybind11 with `FetchContent`, which builds it with the project, or be built with Python's own tools (pip with scikit-build-core).
- **Python's headers have to be on the machine.** On Debian and Ubuntu they are a package of their own, `python3-dev`.
