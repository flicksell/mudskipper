#pragma once
#ifdef __cplusplus
extern "C" {
#endif
int be_sources_answer(void);
const char* be_sources_os(void);
#ifdef __cplusplus
}
#endif
#ifndef BE_SOURCES_BASE
#error "BE_SOURCES_BASE comes from the public defines"
#endif
