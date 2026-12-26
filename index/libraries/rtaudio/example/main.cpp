#include <vector>
#include <rtaudio/RtAudio.h>

int main() {
    std::vector<RtAudio::Api> apis;
    RtAudio::getCompiledApi(apis);
    return apis.empty() ? 1 : 0;
}
