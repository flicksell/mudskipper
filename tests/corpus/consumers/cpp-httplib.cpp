#include <httplib.h>

int main() {
    return httplib::status_message(200)[0] == 'O' ? 0 : 1;
}
