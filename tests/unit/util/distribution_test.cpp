#include <string>

#include "doctest/doctest.h"
#include "util/distribution.hpp"

using mud::Distribution;
using mud::distribution_of;
using mud::install_command;

TEST_CASE("the distribution is ID's, or the nearest known one of ID_LIKE") {
  CHECK(distribution_of("NAME=\"Ubuntu\"\nID=ubuntu\nID_LIKE=debian\n") == Distribution::debian);
  CHECK(distribution_of("ID=linuxmint\nID_LIKE=\"ubuntu debian\"\n") == Distribution::debian);
  CHECK(distribution_of("NAME=\"Fedora Linux\"\nID=fedora\n") == Distribution::fedora);
  CHECK(distribution_of("ID=\"rocky\"\nID_LIKE=\"rhel centos fedora\"\n") == Distribution::fedora);
  CHECK(distribution_of("ID=\"rhel\"\nID_LIKE=\"fedora\"\n") == Distribution::fedora);
  CHECK(distribution_of("ID=\"opensuse-tumbleweed\"\nID_LIKE=\"opensuse suse\"\n") ==
        Distribution::suse);
  CHECK(distribution_of("ID=\"opensuse-leap\"\nID_LIKE=\"suse opensuse\"\n") == Distribution::suse);
  CHECK(distribution_of("ID=\"sles\"\nID_LIKE=\"suse\"\n") == Distribution::suse);
  CHECK(distribution_of("ID=manjaro\r\nID_LIKE=arch\r\n") == Distribution::arch);
  CHECK(distribution_of("NAME=\"Alpine Linux\"\nID=alpine\n") == Distribution::alpine);
}

TEST_CASE("Amazon Linux 2 has yum alone, and 2023 has dnf") {
  const std::string two = "NAME=\"Amazon Linux\"\nVERSION=\"2\"\nID=\"amzn\"\n"
                          "ID_LIKE=\"centos rhel fedora\"\nVERSION_ID=\"2\"\n";
  CHECK(distribution_of(two) == Distribution::amazon2);
  CHECK(mud::install_help_for("git", two) == "sudo yum install git");
  CHECK(std::string(mud::name_in({"a", "f", "s", "r", "l"}, Distribution::amazon2)) == "f");
  CHECK(distribution_of("ID=\"amzn\"\nID_LIKE=\"fedora\"\nVERSION_ID=\"2023\"\n") ==
        Distribution::fedora);
}

TEST_CASE("a word elsewhere in os-release names no distribution") {
  CHECK(distribution_of("") == Distribution::other);
  CHECK(distribution_of("ID=gentoo\nHOME_URL=\"https://www.gentoo.org/search\"\n") ==
        Distribution::other); // "arch" is in "search"
  CHECK(distribution_of("ID=nixos\nNAME=NixOS\nVARIANT_ID=arch\n") == Distribution::other);
  CHECK(distribution_of("ID=archlinuxarm-ish\n") == Distribution::other);
}

TEST_CASE("the install command is the distribution's") {
  CHECK(install_command(Distribution::debian, "git curl") == "sudo apt install git curl");
  CHECK(install_command(Distribution::fedora, "git") == "sudo dnf install git");
  CHECK(install_command(Distribution::suse, "git") == "sudo zypper install git");
  CHECK(install_command(Distribution::arch, "git") == "sudo pacman -S git");
  CHECK(install_command(Distribution::alpine, "git") == "apk add git");
  CHECK(install_command(Distribution::other, "git").empty());
  CHECK(mud::install_help_for("git", "ID=alpine\n") == "apk add git");
  CHECK(mud::install_help_for("git", "ID=gentoo\n") ==
        "install git with your distribution's package manager");
}
