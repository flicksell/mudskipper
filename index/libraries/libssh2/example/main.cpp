#include <libssh2.h>

int main() {
    if (libssh2_init(0) != 0) return 1;
    LIBSSH2_SESSION *session = libssh2_session_init();
    if (session == nullptr) return 1;
    libssh2_session_free(session);
    libssh2_exit();
    return 0;
}
