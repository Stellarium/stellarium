# - Try to find Inno Setup compiler
# Once done this will define
#
#  ISS_COMPILER_FOUND - system has Inno Setup compiler
#  ISS_COMPILER_EXECUTABLE - the full path to the Inno Setup compiler
#  ISS_COMPILER_VERSION_MAJOR - the major version of the Inno Setup compiler
#
# =====================================================================
# Copyright 2022, 2025 Alexander Wolf
#
# All rights reserved.
#
# Redistribution and use in source and binary forms, with or without
# modification, are permitted provided that the following conditions
# are met:
#
# * Redistributions of source code must retain the above copyright
#   notice, this list of conditions and the following disclaimer.
#
# * Redistributions in binary form must reproduce the above copyright
#   notice, this list of conditions and the following disclaimer in the
#   documentation and/or other materials provided with the distribution.
#
# * Neither the names of Kitware, Inc., the Insight Software Consortium,
#   nor the names of their contributors may be used to endorse or promote
#   products derived from this software without specific prior written
#   permission.

# THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
# "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
# LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
# A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
# HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
# SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
# LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
# DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
# THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
# (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
# OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
#

IF (ISS_COMPILER_EXECUTABLE)
  # Already in cache, be silent
  SET (ISS_COMPILER_FIND_QUIETLY TRUE)
ENDIF (ISS_COMPILER_EXECUTABLE)

FIND_PROGRAM(ISS_COMPILER_EXECUTABLE NAMES ISCC)
IF (ISS_COMPILER_EXECUTABLE)
  # ISCC without arguments prints its banner, e.g. "Inno Setup 6 Command-Line Compiler"
  EXECUTE_PROCESS(COMMAND "${ISS_COMPILER_EXECUTABLE}"
    OUTPUT_VARIABLE _iscc_out ERROR_VARIABLE _iscc_out
    RESULT_VARIABLE _iscc_res TIMEOUT 30)
  IF (_iscc_out MATCHES "Inno Setup ([0-9]+)")
    SET(ISS_COMPILER_VERSION_MAJOR ${CMAKE_MATCH_1})
  ENDIF ()
ENDIF ()

IF (ISS_COMPILER_EXECUTABLE AND ISS_COMPILER_VERSION_MAJOR GREATER_EQUAL 6)
  SET(ISS_COMPILER_FOUND TRUE)
  IF (NOT ISS_COMPILER_FIND_QUIETLY)
    MESSAGE(STATUS "Found Inno Setup ${ISS_COMPILER_VERSION_MAJOR} (.iss) compiler: ${ISS_COMPILER_EXECUTABLE}")
  ENDIF ()
ELSE ()
  IF (ISS_COMPILER_EXECUTABLE)
    MESSAGE(WARNING "${ISS_COMPILER_EXECUTABLE} is not Inno Setup 6 or later (detected: '${ISS_COMPILER_VERSION_MAJOR}'). Installer targets are disabled.")
  ENDIF ()
  SET(ISS_COMPILER_FOUND FALSE)
  IF (ISS_COMPILER_REQUIRED)
    MESSAGE(FATAL_ERROR "Inno Setup 6 or later not found")
  ENDIF ()
ENDIF ()
