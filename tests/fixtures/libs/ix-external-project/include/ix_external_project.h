#ifndef IX_EXTERNAL_PROJECT_H
#define IX_EXTERNAL_PROJECT_H
#ifdef __cplusplus
extern "C" {
#endif
/* What the nested configure was given, and a value its library computed. */
const char *ix_ep_toolchain(void);
const char *ix_ep_generator(void);
const char *ix_ep_c_compiler(void);
#ifdef __cplusplus
}
#endif
#endif
