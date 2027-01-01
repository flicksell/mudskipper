# Each line `Name number` of FROM becomes {"Name", number}, in TO.
file(STRINGS "${FROM}" lines)
set(out "")
foreach(line IN LISTS lines)
  string(REGEX REPLACE "^([A-Za-z]+) ([0-9]+)$" "{\"\\1\", \\2},\n" line "${line}")
  string(APPEND out "${line}")
endforeach()
file(WRITE "${TO}" "${out}")
