## Platforms

- **Windows:** `date/tz.h` needs a time zone database. Windows has none in the form it reads, so name the folder of one with `date::set_install` before the first use. `date/date.h` alone needs nothing.
