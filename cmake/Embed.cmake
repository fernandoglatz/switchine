# Writes the bytes of a file as a C++ array: switchine_embed(<file> <name> <out.cpp>)
function(switchine_embed file name out)
  file(READ ${file} _hex HEX)
  string(REGEX REPLACE "(..)" "0x\\1," _bytes "${_hex}")
  file(CONFIGURE OUTPUT ${out} CONTENT
    "extern const unsigned char ${name}[];\nextern const unsigned int ${name}_size;\nconst unsigned char ${name}[] = {${_bytes}};\nconst unsigned int ${name}_size = sizeof(${name});\n"
    @ONLY)
endfunction()
