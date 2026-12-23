#include <easylogging++.h>

INITIALIZE_EASYLOGGINGPP

int main() {
    el::Configurations quiet;
    quiet.setToDefault();
    quiet.setGlobally(el::ConfigurationType::ToFile, "false");
    el::Loggers::reconfigureLogger("default", quiet);
    LOG(INFO) << "hello";
    return el::Loggers::hasFlag(el::LoggingFlag::MultiLoggerSupport) ? 1 : 0;
}
