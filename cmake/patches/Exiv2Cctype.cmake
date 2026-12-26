# Exiv2's value.cpp uses std::isdigit, which is declared in <cctype>.
SET(valueFile "${EXIV2_SOURCE_DIR}/src/value.cpp")
FILE(READ "${valueFile}" source)
STRING(REPLACE
     "// + standard includes\n#include <sstream>\n\n"
     "// + standard includes\n#include <sstream>\n#include <cctype>\n\n"
     patchedSource "${source}")
IF(NOT patchedSource STREQUAL source)
     FILE(WRITE "${valueFile}" "${patchedSource}")
ENDIF()
