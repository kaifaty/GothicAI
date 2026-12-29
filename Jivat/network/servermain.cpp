#include "coopruntime.h"

#include <cstdio>
#include <exception>
#ifdef _WIN32
#include "utils/windowsargs.h"
#endif

int main(int argc,char** argv) try {
  if(argc!=4) {
    std::fputs("Usage: jivat-server PACKAGE NEW_SAVE IPv4:PORT\n",stderr);
    return 2;
    }
#ifdef _WIN32
  const auto args = FileUtil::windowsArguments();
#else
  const auto args = argv;
#endif
  Jivat::Network::runDedicated(args[1],args[2],args[3]);
  return 0;
  }
catch(const std::exception& e) {
  std::fprintf(stderr,"jivat-server: %s\n",e.what());
  return 1;
  }
