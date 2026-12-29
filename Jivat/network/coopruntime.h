#pragma once

#include <string>

namespace Jivat::Network {
int runLauncher(int argc,char** argv);
void runDedicated(const std::string& package,const std::string& save,const std::string& address,
                  const std::string& resume);
}
