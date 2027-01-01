/* int signpost_steps(void) */
#if defined(__APPLE__)
#define NAME _signpost_steps
#else
#define NAME signpost_steps
#endif

.text
.globl NAME
NAME:
#if defined(__x86_64__)
    movl $3, %eax
    ret
#else
    mov w0, #3
    ret
#endif

#if defined(__linux__)
.section .note.GNU-stack,"",%progbits
#endif
