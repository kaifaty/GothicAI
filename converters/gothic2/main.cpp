#include "baseimport.h"
#include "basestore.h"
#include "outputunits.h"
#include "programdata.h"
#include "stocklanguage.h"
#include "videodata.h"
#include <zenkit/Logger.hh>

#include <iostream>

namespace fs = std::filesystem;

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
  try {
    if(argc!=3)
      throw std::runtime_error("usage: gothic2-import INSTALL NEW_DIRECTORY");
    const fs::path input=fs::canonical(argv[1]), out=fs::absolute(argv[2]);
    if(!fs::is_directory(input) || !fs::create_directory(out))
      throw std::runtime_error("expected an installation and a new output directory");
    zenkit::Logger::set(zenkit::LogLevel::ERROR,BaseImport::onZenkitLog);
    const auto base=out/"base";
    BaseImport::build(input,base);
    const auto programs=ProgramData::readIndex(base/"programs");
    const auto units=OutputUnits::readIndex(base/"outputunits");
    const auto stock=ProgramData::stockSelection(programs,units);
    if(!stock)
      throw std::runtime_error("unsupported Gothic II program and dialogue selection");
    if(stock->profile==&NativeBaseCatalog::polish)
      BaseStore::verifyPolishMedia(base);
    VideoData::build(input,out/"videos",{},nullptr,3);
    if(!VideoData::matches(out/"videos",VideoData::identifyFromBase(base)))
      throw std::runtime_error("video import failed");
    std::cout << "profile " << stock->profile->name << '\n';
    return 0;
    }
  catch(const std::exception& e) {
    std::cerr << "gothic2-import: " << e.what() << '\n';
    return 1;
    }
  }
