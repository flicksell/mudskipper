#include <libssh/libssh.h>

int main() {
    ssh_session session = ssh_new();
    if (session == nullptr) return 1;
    int ok = ssh_options_set(session, SSH_OPTIONS_HOST, "localhost");
    ssh_free(session);
    return ok == SSH_OK ? 0 : 1;
}
