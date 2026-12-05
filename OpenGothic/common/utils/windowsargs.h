#pragma once

#include "utf8path.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <memory>
#include <system_error>
#include <vector>

namespace FileUtil {

// The CRT's narrow argv can replace characters outside the system code page.
inline std::vector<std::string> windowsArguments(int first=0) {
  int count=0;
  std::unique_ptr<wchar_t*,decltype(&LocalFree)> wide(CommandLineToArgvW(GetCommandLineW(),&count),LocalFree);
  if(!wide)
    throw std::system_error(int(GetLastError()),std::system_category(),"read Unicode command line");
  std::vector<std::string> args;
  args.reserve(size_t(count));
  for(int i=first;i<count;++i)
    args.push_back(pathToUtf8(wide.get()[i]));
  return args;
  }

}
