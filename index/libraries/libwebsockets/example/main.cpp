#include <libwebsockets.h>

int main() {
    lws_set_log_level(0, nullptr);
    struct lws_context_creation_info info;
    lws_context_info_defaults(&info, nullptr);
    info.port = CONTEXT_PORT_NO_LISTEN;
    struct lws_context *context = lws_create_context(&info);
    if (context == nullptr) return 1;
    lws_context_destroy(context);
    return 0;
}
