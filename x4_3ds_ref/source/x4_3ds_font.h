/* 8x8 bitmap font for the 3DS lower panel.
 *
 * The shared core indexes the font by character code with one byte per
 * row, so the table covers the printable ASCII range.
 */
#ifndef X4_3DS_FONT_H
#define X4_3DS_FONT_H

#define X4_3DS_FONT_FIRST  32
#define X4_3DS_FONT_LAST   126
/* The core indexes the table with the raw character code, so the table
 * covers the whole byte range and the unused codes stay blank. */
#define X4_3DS_FONT_CODES  256
#define X4_3DS_FONT_BYTES  (X4_3DS_FONT_CODES * 8)

extern const unsigned char x4_3ds_font[X4_3DS_FONT_BYTES];

#endif
