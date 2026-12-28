#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>

namespace Jivat::Network {

// One lifetime on the networking thread, spanning all servers and clients.
struct Runtime final {
  Runtime();
  ~Runtime();
  Runtime(const Runtime&)=delete;
  Runtime& operator=(const Runtime&)=delete;
};

struct Compatibility {
  uint32_t protocol;
  std::array<uint8_t,32> packages;
};

struct Invitation {
  uint32_t participant;
  std::array<uint8_t,2048> token;
};

enum class Admission { Pending, Accepted, WrongProtocol, WrongPackages, Full, Disconnected };

class Host final {
  public:
    Host(const std::string& address, int capacity, Compatibility version);
    ~Host();
    bool ready() const;
    uint16_t port() const;
    Invitation invite(uint32_t participant, const std::string& publicAddress) const;
    void tick(double seconds);
    uint32_t participant(int slot) const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

class Guest final {
  public:
    Guest(const Invitation& invitation, Compatibility version);
    ~Guest();
    Admission tick(double seconds);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

}
