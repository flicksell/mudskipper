#pragma once
#ifdef __cplusplus
extern "C" {
#endif
int newt_answer(void);
/* The value of NEWT_FLAVOUR, which only a toolchain file defines. */
int newt_flavour(void);
/* What its configure learned from a program that it ran. */
int newt_measured(void);
const char* newt_processor(void);
#ifdef __cplusplus
}
#endif
