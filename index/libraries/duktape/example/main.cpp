#include <duktape.h>

int main() {
    duk_context* context = duk_create_heap_default();
    duk_eval_string(context, "1 + 2");
    int sum = duk_get_int(context, -1);
    duk_destroy_heap(context);
    return sum == 3 ? 0 : 1;
}
