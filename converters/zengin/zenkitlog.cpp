#include "zenkitlog.h"

#include <iostream>
#include <zenkit/Logger.hh>

namespace {
thread_local bool preparingVideo = false;
}

void ZenKitLog::write(zenkit::LogLevel level, const char*, const char* message) {
  if(preparingVideo) return;
  switch(level) {
    case zenkit::LogLevel::ERROR:
    case zenkit::LogLevel::WARNING:
      std::cerr << "[zenkit] " << message << '\n';
      break;
    case zenkit::LogLevel::INFO:
    case zenkit::LogLevel::DEBUG:
    case zenkit::LogLevel::TRACE:
      std::clog << "[zenkit] " << message << '\n';
      break;
    }
  }

void ZenKitLog::install(Level level) {
  zenkit::Logger::set(level==Level::Info ? zenkit::LogLevel::INFO : zenkit::LogLevel::WARNING,write);
  }

void ZenKitLog::silenceForVideo() {
  preparingVideo = true;
  }
