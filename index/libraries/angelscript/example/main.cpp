#include <angelscript.h>

int main() {
    asIScriptEngine* engine = asCreateScriptEngine();
    if (!engine) return 1;
    engine->ShutDownAndRelease();
    return 0;
}
