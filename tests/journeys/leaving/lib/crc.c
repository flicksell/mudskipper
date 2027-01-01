unsigned sky_checksum(const char* text) {
  unsigned sum = 7;
  while (*text) sum = sum * 31 + (unsigned char)*text++;
  return sum;
}
