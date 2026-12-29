#include "baseimport.h"
#include "basestore.h"
#include "outputunits.h"
#include "programdata.h"
#include "stocklanguage.h"
#include "videodata.h"
#include <zenkit/Logger.hh>

#include <iostream>

namespace fs = std::filesystem;

namespace {
std::string_view buildBase(const fs::path& input, const fs::path& base, const BaseImport::Progress& progress,
                           const fs::path& previous={}) {
  BaseImport::build(input,base,progress,previous);
  const auto programs=ProgramData::readIndex(base/"programs");
  const auto units=OutputUnits::readIndex(base/"outputunits");
  const auto stock=ProgramData::stockSelection(programs,units);
  if(!stock)
    throw std::runtime_error("unsupported Gothic II program and dialogue selection");
  if(stock->profile==&NativeBaseCatalog::polish)
    BaseStore::verifyPolishMedia(base);
  return stock->profile->name;
  }

// BaseStore reserves a temporary directory before invoking a provider.
void buildPart(const fs::path& input, const fs::path& out, bool videos, const fs::path& previous) {
  // An incremental base validates both paths before creating any directories.
  if(previous.empty() && !fs::create_directory(out) && (!fs::is_directory(fs::symlink_status(out)) || !fs::is_empty(out)))
    throw std::runtime_error("expected a new or empty output directory");

  // Conversion routines print details to cout. Reserve stdout for the completion report.
  struct Redirect {
    std::streambuf* original;
    ~Redirect() { std::cout.rdbuf(original); }
    } redirect{std::cout.rdbuf(std::cerr.rdbuf())};
  if(videos)
    VideoData::build(input,out);
  else
    buildBase(input,out,[](std::string_view message) { std::cerr << message << '\n'; },previous);
  std::ostream report(redirect.original);
  report << R"({"schema":1,"game":"gothic2","kind":")" << (videos ? "videos" : "base")
         << R"(","status":"complete"})" << std::endl;
  }
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
  try {
    const bool part=argc==4 || (argc==5 && fs::path(argv[1])=="base");
    if(argc!=3 && !(part && (fs::path(argv[1])=="base" || fs::path(argv[1])=="videos")))
      throw std::runtime_error("usage: gothic2-import [base|videos] INSTALL NEW_DIRECTORY [PREVIOUS_BASE for base only]");
    const fs::path input=fs::canonical(argv[part ? 2 : 1]), out=fs::absolute(argv[part ? 3 : 2]);
    if(!fs::is_directory(input))
      throw std::runtime_error("expected an installation directory");
    zenkit::Logger::set(zenkit::LogLevel::ERROR,BaseImport::onZenkitLog);
    if(part) {
      buildPart(input,out,fs::path(argv[1])=="videos",argc==5 ? fs::path(argv[4]) : fs::path{});
      return 0;
      }

    if(!fs::create_directory(out))
      throw std::runtime_error("expected a new output directory");
    const auto base=out/"base";
    const auto profile=buildBase(input,base,{});
    VideoData::build(input,out/"videos",{},nullptr,3);
    if(!VideoData::matches(out/"videos",VideoData::identifyFromBase(base)))
      throw std::runtime_error("video import failed");
    std::cout << "profile " << profile << '\n';
    return 0;
    }
  catch(const std::exception& e) {
    std::cerr << "gothic2-import: " << e.what() << '\n';
    return 1;
    }
  }
