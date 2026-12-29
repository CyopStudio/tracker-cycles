#ifndef LIBS_NEWDISPLAY_INFLATE_H_
#define LIBS_NEWDISPLAY_INFLATE_H_

#include <stdint.h>

// Unpacks raw deflate data (RFC 1951) made by our own tools (the fonts:
// util/pack_fonts.py). Returns the size of what it unpacked, or -1 when the
// data is damaged or doesn't fit in max bytes.
int inflateData(const uint8_t* packed, int size, uint8_t* out, int max);

#endif /* LIBS_NEWDISPLAY_INFLATE_H_ */
