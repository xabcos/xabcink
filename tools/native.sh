# Shared flags for the native test programs. Keep instrumented objects separate.
flags=(-arch arm64 -std=c++17 -Wall -Wextra -Werror -Iout -Isrc -Imain)
art=out/illustration.o
if [[ ${XABC_SANITIZE:-OFF} == ON ]]; then
  flags+=(-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
  art=out/illustration-sanitized.o
else
  flags+=(-O3)
fi
if [[ ! -f $art || src/illustration.cpp -nt $art || src/illustration.h -nt $art ||
      main/stb_image.h -nt $art || tools/native.sh -nt $art ]]; then
  clang++ "${flags[@]}" -c src/illustration.cpp -o "$art"
fi
core=(src/reader.cpp src/epub.cpp "$art")
