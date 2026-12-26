#include <QAudioFormat>

int main() {
    QAudioFormat fmt;
    fmt.setSampleRate(44100);
    return fmt.sampleRate() == 44100 ? 0 : 1;
}
