int seal_crypto(void);
int seal_origin(void) { return seal_crypto() + 6; }
