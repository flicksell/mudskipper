#include <quill/Backend.h>
#include <quill/Frontend.h>
#include <quill/LogMacros.h>
#include <quill/Logger.h>
#include <quill/sinks/ConsoleSink.h>

int main() {
    quill::Backend::start();
    auto sink = quill::Frontend::create_or_get_sink<quill::ConsoleSink>("console");
    quill::Logger *logger = quill::Frontend::create_or_get_logger("root", std::move(sink));
    LOG_INFO(logger, "hello {}", 42);
    logger->flush_log();
    return 0;
}
