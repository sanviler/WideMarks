# Third-party sources built into WideMarks

- `libchdr/`: libchdr by Romain Tisserand (BSD 3-Clause, `libchdr/LICENSE.txt`), commit 47d7941 of
  <https://github.com/rtissera/libchdr>, with its `deps/` (LZMA SDK 26.02 public domain, miniz 3.1.2 MIT, Zstandard
  1.5.7 decoder BSD 3-Clause) and `include/dr_libs/dr_flac.h` (public domain or MIT-0). Unchanged, without the
  upstream `tests/`, `docs/`, `contrib/` folders; `deps/zstd-1.5.7/LICENSE` added (the BSD text the zstd headers
  refer to). Used by `common/disc` to read CHD images of the players' CDs. See `THIRD_PARTY.md`.
