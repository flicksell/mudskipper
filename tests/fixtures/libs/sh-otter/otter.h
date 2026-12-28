#pragma once
#if defined(_WIN32) && defined(OTTER_BUILD)
#define OTTER_API __declspec(dllexport)
#elif defined(_WIN32) && defined(OTTER_DLL)
#define OTTER_API __declspec(dllimport)
#else
#define OTTER_API
#endif
#ifdef OTTER_DLL
#define OTTER_KIND "shared"
#else
#define OTTER_KIND "static"
#endif
#ifdef __cplusplus
extern "C" {
#endif
/* A variable: without the define of the shared build a program on Windows does not link it. */
extern OTTER_API int otter_calls;
OTTER_API int otter_answer(void);
#ifdef __cplusplus
}
#endif
