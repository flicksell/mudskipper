#include <tinyxml2.h>

#include <cstdio>

int main() {
  tinyxml2::XMLDocument document;
  document.Parse("<menu><dish>soup</dish></menu>");
  const tinyxml2::XMLElement* menu = document.FirstChildElement("menu");
  std::printf("today: %s\n", menu ? menu->FirstChildElement("dish")->GetText() : "nothing");
}
