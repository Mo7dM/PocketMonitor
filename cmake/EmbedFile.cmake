# Usage: cmake -DIN=<file> -DOUT=<header> -P EmbedFile.cmake
# Writes `static const unsigned char kViewerHtml[] = { ... };`
file(READ "${IN}" hex HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
string(REGEX REPLACE "(0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,)" "\\1\n" bytes "${bytes}")
file(WRITE "${OUT}" "// Generated from ${IN} - do not edit\nstatic const unsigned char kViewerHtml[] = {\n${bytes}\n};\n")
