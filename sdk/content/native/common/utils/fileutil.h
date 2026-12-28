#pragma once

#include <functional>
#include <initializer_list>
#include <string_view>
#include <string>

namespace FileUtil {
  namespace Directory {
    enum FileType { FT_Dir, FT_File };
    void scan(const std::u16string& path, const std::function<void(const std::u16string&,FileType)>& visit);
    }

  bool exists(const std::u16string& path);
  std::u16string caseInsensitiveSegment(std::u16string_view path, const char16_t* segment, Directory::FileType type);
  std::u16string nestedPath(std::u16string_view gpath, const std::initializer_list<const char16_t*> &name, Directory::FileType type);
  }
