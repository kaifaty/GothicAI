#include "fileutil.h"

#include <filesystem>

namespace fs = std::filesystem;

void FileUtil::Directory::scan(const std::u16string& path, const std::function<void(const std::u16string&,FileType)>& visit) {
  std::error_code ec;
  fs::directory_iterator entries(path,ec);
  if(ec==std::errc::no_such_file_or_directory || ec==std::errc::not_a_directory)
    return; // Optional language and music directories.
  if(ec)
    throw fs::filesystem_error("cannot scan directory",path,ec);
  for(const auto& entry:entries) {
    // Match native directory order for equal-timestamp archives. Never recurse into symlinks.
    const auto type=fs::is_directory(entry.symlink_status()) ? FT_Dir : FT_File;
    visit(entry.path().filename().u16string(),type);
    }
  }

bool FileUtil::exists(const std::u16string &path) {
  std::error_code ec;
  return fs::exists(path,ec);
  }

std::u16string FileUtil::caseInsensitiveSegment(std::u16string_view pathv,const char16_t* segment,Directory::FileType type) {
  auto path = std::u16string(pathv);
  std::u16string next = path+segment;
  if(FileUtil::exists(next)) {
    if(type==Directory::FT_File)
      return next;
    return next+u"/";
    }

  Directory::scan(path,[&path,&next,&segment,type](const std::u16string& p, Directory::FileType t){
    if(t!=type)
      return;
    for(size_t i=0;;++i) {
      char16_t cs = segment[i];
      char16_t cp = p[i];
      if('A'<=cs && cs<='Z')
        cs = char16_t(cs-'A'+'a');
      if('A'<=cp && cp<='Z')
        cp = char16_t(cp-'A'+'a');

      if(cs!=cp)
        return;
      if(cs=='\0')
        break;
      }

    next = path+p;
    });
  if(type==Directory::FT_File)
    return next;
  return next+u"/";
  }

std::u16string FileUtil::nestedPath(std::u16string_view gpath, const std::initializer_list<const char16_t*> &name, Directory::FileType type) {
  std::u16string path = std::u16string(gpath);
  for(auto& segment:name)
    path = caseInsensitiveSegment(path,segment, (segment==*(name.end()-1)) ? type : Directory::FT_Dir);
  return path;
  }
