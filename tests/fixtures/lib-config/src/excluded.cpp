// Must NOT be compiled into the library because [lib].sources only lists src/kept.cpp.
#include "libcfg/api.hpp"

namespace {
struct ExcludedRegistrar {
  ExcludedRegistrar() { libcfg::mark_excluded(); }
} excluded_registrar;
} // namespace
