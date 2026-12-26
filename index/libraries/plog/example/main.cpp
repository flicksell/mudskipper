#include <plog/Log.h>
#include <plog/Formatters/TxtFormatter.h>
#include <plog/Initializers/ConsoleInitializer.h>

int main() {
    plog::init<plog::TxtFormatter>(plog::info, plog::streamStdOut);
    PLOG_INFO << "hello";
    return plog::get() != nullptr ? 0 : 1;
}
