#include <flatbuffers/flatbuffers.h>

int main() {
    flatbuffers::FlatBufferBuilder fbb;
    auto s = fbb.CreateString("ok");
    fbb.Finish(s);
    return fbb.GetSize() > 0 ? 0 : 1;
}
