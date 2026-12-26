#include <vector>
#include <rtmidi/RtMidi.h>

int main() {
    std::vector<RtMidi::Api> apis;
    RtMidi::getCompiledApi(apis);
    return apis.empty() ? 1 : 0;
}
