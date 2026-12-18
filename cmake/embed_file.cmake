# Writes a C++ source file that holds the bytes of INPUT as the array SYMBOL and its length as
# SYMBOL_size, so data files (fonts) are part of the executable. Usage: cmake -DINPUT=<file>
# -DOUTPUT=<file.cpp> -DSYMBOL=<name> -P embed_file.cmake
file(READ "${INPUT}" hex HEX)
string(LENGTH "${hex}" hexLength)
math(EXPR byteCount "${hexLength} / 2")

# Break the hex text into lines of 32 bytes before turning it into a list of numbers, so the
# generated file has short lines.
string(REPEAT "[0-9a-f]" 64 linePattern)
string(REGEX REPLACE "(${linePattern})" "\\1\n" hex "${hex}")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")

file(
    WRITE "${OUTPUT}"
    "// Generated from ${INPUT} by embed_file.cmake.\n" "#include <cstddef>\n"
    "extern const unsigned char ${SYMBOL}[] = {\n${bytes}};\n"
    "extern const std::size_t ${SYMBOL}_size = ${byteCount};\n")
