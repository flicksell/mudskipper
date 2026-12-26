#include <tinyxml2.h>

int main() {
    tinyxml2::XMLDocument document;
    return document.Parse("<a/>") == tinyxml2::XML_SUCCESS ? 0 : 1;
}
