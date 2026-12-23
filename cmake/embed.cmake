# Turns every interface file into a byte array the program can serve.
# UI_DIRS lists the folders, separated by "|".
string(REPLACE "|" ";" UI_DIRS "${UI_DIRS}")
set(ARRAYS "")
set(TABLE "")
set(INDEX 0)
foreach(UI_DIR IN LISTS UI_DIRS)
  file(GLOB_RECURSE FILES RELATIVE ${UI_DIR} ${UI_DIR}/*)
  list(SORT FILES)
  foreach(NAME IN LISTS FILES)
    if(NAME MATCHES "LICENSE")
      continue()
    endif()
    file(READ ${UI_DIR}/${NAME} HEX_TEXT HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," BYTES "${HEX_TEXT}")
    string(REGEX REPLACE "(0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,0x..,)" "\\1\n" BYTES "${BYTES}")
    string(APPEND ARRAYS "static const unsigned char file_${INDEX}[] = {\n${BYTES}\n};\n")
    string(APPEND TABLE "    {\"/${NAME}\", file_${INDEX}, sizeof(file_${INDEX})},\n")
    math(EXPR INDEX "${INDEX} + 1")
  endforeach()
endforeach()
file(WRITE ${OUTPUT}
"// Generated from the ui folders by cmake/embed.cmake. Do not edit.
#include \"assets.hpp\"
${ARRAYS}
const std::vector<Asset>& embedded_assets() {
  static const std::vector<Asset> assets = {
${TABLE}  };
  return assets;
}
")
