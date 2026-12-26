#include <pugixml.hpp>

int main() {
    pugi::xml_document document;
    return document.load_string("<a/>") ? 0 : 1;
}
