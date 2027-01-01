#include "coopruntime.h"

#include <cstdio>
#include <exception>
#include <string_view>
#ifdef _WIN32
#include "utils/windowsargs.h"
#endif

int main(int argc,char** argv) try {
  if(argc!=4 && !(argc==6 && std::string_view(argv[4])=="--resume" && argv[5][0])) {
    std::fputs("Usage: jivat-server PACKAGE NEW_SAVE IPv4:PORT [--resume OLD_SAVE]\n",stderr);
    return 2;
    }
#ifdef _WIN32
  const auto args = FileUtil::windowsArguments();
#else
  const auto args = argv;
#endif
  Jivat::Network::runDedicated(args[1],args[2],args[3],argc==6 ? args[5] : "");
  return 0;
  }
catch(const std::exception& e) {
  std::fprintf(stderr,"jivat-server: %s\n",e.what());
  return 1;
  }
