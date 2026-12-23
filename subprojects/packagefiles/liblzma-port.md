# liblzma Meson build port

xz upstream ships Autotools and CMake builds. `packagefiles/liblzma/` carries
the Meson build overlaid by `subprojects/liblzma.wrap` on the xz 5.8.5 source
tree. liblzma and its tests are under 0BSD; the Meson build files are under the
MIT license in `packagefiles/liblzma/LICENSE.build`.

- The port is derived from the WrapDB `liblzma_5.2.12-3` Meson packaging
  (https://wrapdb.mesonbuild.com/v2/liblzma_5.2.12-3/liblzma.wrap).
- Changes for 5.8.5: updated the project version, configuration template,
  feature probes, and library source list to the xz 5.8.5 tree (including
  ARM64/LoongArch CRC checks, CLMUL/SIMD probes, MicroLZMA, lzip decoding, and
  multithreaded stream decoder support). `config.h.meson` is regenerated from
  the upstream `config.h.in` with autoconf `#undef` markers converted to
  `#mesondefine`. The port builds the liblzma library and selected upstream
  unit tests; the xz command-line tools are not built.
- Keep this README outside `packagefiles/liblzma/`: `patch_directory` copies
  every file in that directory over the upstream source tree.

When WrapDB publishes an xz 5.8.5 or newer wrap, prefer replacing this port
with the WrapDB files.
