Two shader pairs of xsdk's own (https://github.com/xenosworks/xsdk, MIT, `LICENSES/xsdk-MIT.txt`), as it built them, at
the commit `.xsdk-version` pins: `src/text_shaders.h`, which draws an atlas's quads in one colour, and
`tests/triangle_shaders.h`, which draws triangles with a colour at each corner. `src/draw_console.c` draws everything
with them, so the app needs no shader compiler in its build.
