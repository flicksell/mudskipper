#pragma once

#if defined(_WIN32)
#  ifdef lib_config_EXPORTS
#    define LIBCFG_API __declspec(dllexport)
#  else
#    define LIBCFG_API __declspec(dllimport)
#  endif
#else
#  define LIBCFG_API
#endif

namespace libcfg {

LIBCFG_API int value();
LIBCFG_API void mark_excluded();
LIBCFG_API int was_excluded();

} // namespace libcfg
