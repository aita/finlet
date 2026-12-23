`stb_truetype.h` from https://github.com/nothings/stb (commit 9600522), unmodified. Public domain or MIT;
see `LICENSE`. `src/fonts.cpp` uses it to read fonts and to draw their glyphs. It trusts the font file, so a
program gives Finlet only fonts it trusts.

`stb_image.h` and `stb_image_write.h` are from the same place, unmodified. `src/bitmap.cpp` uses
them to read PNG, JPEG, BMP and GIF pictures and to write PNG.
