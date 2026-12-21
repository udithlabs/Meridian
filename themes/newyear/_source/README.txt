Meridian New Year LED Art-to-Code Generator
===========================================

Turns 11 panoramic landmark images (PNG/JPG, East -> West order) into pure C++17
code (`src/scene_dotmatrix_art_data.h`) so Meridian ships high-resolution 192x60
255-color RLE LED pixel art directly inside `Meridian.exe` with zero external
runtime image files and zero extra installer payload files.

Order of the 11 entries in image_list.txt:
  00  NZL  New Zealand   (Auckland)
  01  AUS  Australia     (Sydney)
  02  JPN  Japan         (Tokyo)
  03  CHN  China         (Beijing)
  04  SGP  Singapore     (Singapore)
  05  LKA  Sri Lanka     (Colombo)
  06  UAE  UAE           (Dubai)
  07  RUS  Russia        (Moscow)
  08  FRA  France        (Paris)
  09  GBR  United Kingdom (London)
  10  USA  USA           (New York)

Line format in image_list.txt (one entry per line, `#` comments allowed):
  path/to/image.png
  path/to/image.png | y0 y1 [maxStretch]
  (y0, y1 in 0..1 override vertical crop band; maxStretch defaults to 1.08;
   use 1.00 to preserve strict circles such as the London Eye.)

Build & Run (Windows, MinGW-w64 g++ on PATH):
  g++ -std=c++17 -O2 -Wall -Wextra -Werror pack_led_art.cpp -o pack_led_art.exe -lwindowscodecs -lole32
  pack_led_art.exe image_list.txt ..\..\..\src\scene_dotmatrix_art_data.h preview_out

Note: Do not leave compiled .exe or preview PNGs inside themes/newyear/_source/.
setup/pack.py automatically skips `_source/` when packing the installer.
