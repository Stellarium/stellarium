# Backport Exiv2 commit 9b33a93e47559eb59e1df4672ffb51550415acbd to v0.28.3.
SET(basicIoFile "${EXIV2_SOURCE_DIR}/src/basicio.cpp")
FILE(READ "${basicIoFile}" source)
# Match the lines around fopen so the replacement can only be applied once.
STRING(REPLACE
     [=[
  p_->opMode_ = Impl::opSeek;
  p_->fp_ = ::fopen(path().c_str(), mode.c_str());
  if (!p_->fp_)
]=]
     [=[
  p_->opMode_ = Impl::opSeek;

#ifndef _WIN32
  p_->fp_ = ::fopen(path().c_str(), mode.c_str());
#else
  const auto pathLength = static_cast<int>(path().size());
  const auto pathSize = MultiByteToWideChar(CP_UTF8, 0, path().c_str(), pathLength, nullptr, 0);
  std::wstring pathW(pathSize, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, path().c_str(), pathLength, pathW.data(), pathSize);

  const auto modeLength = static_cast<int>(mode.size());
  const auto modeSize = MultiByteToWideChar(CP_UTF8, 0, mode.c_str(), modeLength, nullptr, 0);
  std::wstring modeW(modeSize, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, mode.c_str(), modeLength, modeW.data(), modeSize);

  p_->fp_ = ::_wfopen(pathW.c_str(), modeW.c_str());
#endif

  if (!p_->fp_)
]=]
     patchedSource "${source}")
IF(NOT patchedSource STREQUAL source)
     FILE(WRITE "${basicIoFile}" "${patchedSource}")
ENDIF()

SET(futilsFile "${EXIV2_SOURCE_DIR}/src/futils.cpp")
FILE(READ "${futilsFile}" source)
STRING(REPLACE
     "#ifdef EXV_ENABLE_FILESYSTEM\n  return fs::exists(path);\n#else\n"
     "#ifdef EXV_ENABLE_FILESYSTEM\n  return fs::exists(fs::u8path(path));\n#else\n"
     patchedSource "${source}")
IF(NOT patchedSource STREQUAL source)
     FILE(WRITE "${futilsFile}" "${patchedSource}")
ENDIF()
