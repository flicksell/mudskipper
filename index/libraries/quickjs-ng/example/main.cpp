#include <quickjs.h>

int main() {
    JSRuntime* runtime = JS_NewRuntime();
    JSContext* context = JS_NewContext(runtime);
    JSValue value = JS_Eval(context, "1 + 2", 5, "main.js", JS_EVAL_TYPE_GLOBAL);
    int32_t sum = 0;
    JS_ToInt32(context, &sum, value);
    JS_FreeValue(context, value);
    JS_FreeContext(context);
    JS_FreeRuntime(runtime);
    return sum == 3 ? 0 : 1;
}
