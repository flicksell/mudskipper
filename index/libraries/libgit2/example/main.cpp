#define GIT_STATIC
#include <git2.h>

int main() {
    if (git_libgit2_init() < 1) return 1;
    git_oid id;
    int ok = git_oid_fromstr(&id, "0123456789abcdef0123456789abcdef01234567");
    git_libgit2_shutdown();
    return ok;
}
