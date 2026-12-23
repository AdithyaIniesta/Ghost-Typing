# Turns every interface file into a byte array the program can serve.
file(GLOB_RECURSE FILES RELATIVE ${UI_DIR}
  ${UI_DIR}/*.html ${UI_DIR}/*.css ${UI_DIR}/*.js ${UI_DIR}/*.woff2)
list(SORT FILES)
set(ARRAYS "")
set(TABLE "")
set(INDEX 0)
foreach(NAME IN LISTS FILES)
  file(READ ${UI_DIR}/${NAME} HEX_TEXT HEX)
  string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," BYTES "${HEX_TEXT}")
  string(REGEX REPLACE "(0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,)" "\\1\n" BYTES "${BYTES}")
  string(APPEND ARRAYS "static const unsigned char file_${INDEX}[] = {\n${BYTES}\n};\n")
  string(APPEND TABLE "    {\"/${NAME}\", file_${INDEX}, sizeof(file_${INDEX})},\n")
  math(EXPR INDEX "${INDEX} + 1")
endforeach()
file(WRITE ${OUTPUT}
"// Generated from ui/ by cmake/embed.cmake. Do not edit.
#include \"assets.hpp\"
${ARRAYS}
const std::vector<Asset>& embedded_assets() {
  static const std::vector<Asset> assets = {
${TABLE}  };
  return assets;
}
")
