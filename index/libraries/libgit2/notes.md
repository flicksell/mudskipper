## Platforms

- **Windows:** define `GIT_STATIC` in the code that includes `git2.h` (`defines = ["GIT_STATIC"]` in your `mud.toml` target). Without it the headers ask for a DLL, and the link stops at `__imp_git_libgit2_init`.
