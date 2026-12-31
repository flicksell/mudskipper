target_compile_definitions(jolt PUBLIC $<$<CONFIG:Debug>:JPH_DEBUG>)
target_precompile_headers(jolt PRIVATE "${MUD_PROJECT_DIR}/Jolt/Jolt.h")
target_precompile_headers(test_unit-tests PRIVATE "${MUD_PROJECT_DIR}/Jolt/Jolt.h")
target_include_directories(test_unit-tests PRIVATE "${MUD_PROJECT_DIR}/UnitTests")
set_target_properties(${MUD_TARGETS} PROPERTIES INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)

# The instruction sets, which the users of the library have to compile with too. Not with MSVC: Jolt's own
# CMake files set them for Visual Studio's generator only.
if(NOT MSVC AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64)$")
  target_compile_definitions(jolt PUBLIC JPH_USE_AVX2 JPH_USE_AVX JPH_USE_SSE4_1 JPH_USE_SSE4_2 JPH_USE_LZCNT
    JPH_USE_TZCNT JPH_USE_F16C JPH_USE_FMADD)
  target_compile_options(jolt PUBLIC -mavx2 -mbmi -mpopcnt -mlzcnt -mf16c -mfma -mfpmath=sse)
endif()

if(MSVC)
  target_compile_definitions(jolt PUBLIC JPH_FLOATING_POINT_EXCEPTIONS_ENABLED)
  target_compile_options(jolt PUBLIC /Zc:__cplusplus /GR- /fp:fast /fp:except- /Zc:inline)
else()
  target_compile_options(jolt PUBLIC -fno-rtti -fno-exceptions -pthread)
  target_link_options(jolt PUBLIC -pthread)
  if(CMAKE_SYSTEM_PROCESSOR MATCHES "^x86")
    target_compile_options(jolt PUBLIC -ffp-contract=fast)
  else()
    target_compile_options(jolt PUBLIC -ffp-contract=on)
  endif()
endif()
