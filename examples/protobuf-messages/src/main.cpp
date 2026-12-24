// Writes an address book as Protocol Buffers bytes, reads it back and prints it as JSON.
#include <iostream>
#include <string>

#include <google/protobuf/util/json_util.h>

#include "address_book.pb.h"  // written by protoc during the build

int main() {
  tutorial::AddressBook book;
  tutorial::Person* ada = book.add_people();
  ada->set_name("Ada Lovelace");
  ada->set_email("ada@example.com");
  ada->add_phones("+44 20 7946 0001");
  book.add_people()->set_name("Alan Turing");

  const std::string bytes = book.SerializeAsString();
  tutorial::AddressBook read;
  if (!read.ParseFromString(bytes) || read.people_size() != 2) {
    std::cerr << "the bytes do not read back\n";
    return 1;
  }

  std::string json;
  if (!google::protobuf::util::MessageToJsonString(read, &json).ok()) return 1;
  std::cout << bytes.size() << " bytes: " << json << '\n';
}
