#pragma once

#ifdef _WIN32
#include <winsock2.h>
#else
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <cerrno>
#include <cstdint>
#include <stdexcept>
#include <vector>

// One loopback relay per client. Call step once per simulated tick. The profile
// depends on the datagram ordinal in each direction, never on a wall clock.
class NetworkImpairment final {
  public:
    explicit NetworkImpairment(uint16_t serverPort) {
      sockaddr_in local{};
      local.sin_family = AF_INET;
      local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
      if(bind(socket.fd,reinterpret_cast<sockaddr*>(&local),sizeof(local))!=0)
        throw std::runtime_error("Cannot bind loopback relay");
#ifdef _WIN32
      u_long nonblocking = 1;
      if(ioctlsocket(socket.fd,FIONBIO,&nonblocking)!=0)
        throw std::runtime_error("Cannot set relay to nonblocking mode");
#endif
      AddressSize size = sizeof(local);
      if(getsockname(socket.fd,reinterpret_cast<sockaddr*>(&local),&size)!=0)
        throw std::runtime_error("Cannot read relay port");
      localPort = ntohs(local.sin_port);
      upstream.to = local;
      upstream.to.sin_port = htons(serverPort);
      }

    NetworkImpairment(const NetworkImpairment&) = delete;
    NetworkImpairment& operator=(const NetworkImpairment&) = delete;

    uint16_t port() const { return localPort; }

    void step() {
      ++tick;
      char buffer[65536];
      for(;;) {
        sockaddr_in from{};
        AddressSize size = sizeof(from);
#ifdef _WIN32
        const int n = recvfrom(socket.fd,buffer,sizeof(buffer),0,reinterpret_cast<sockaddr*>(&from),&size);
        if(n<0 && WSAGetLastError()==WSAEWOULDBLOCK)
          break;
#else
        const auto n = recvfrom(socket.fd,buffer,sizeof(buffer),MSG_DONTWAIT,reinterpret_cast<sockaddr*>(&from),&size);
        if(n<0 && (errno==EAGAIN || errno==EWOULDBLOCK))
          break;
#endif
        if(n<0)
          throw std::runtime_error("Cannot receive relay datagram");
        if(from.sin_addr.s_addr!=htonl(INADDR_LOOPBACK))
          continue;
        const bool reply = from.sin_port==upstream.to.sin_port;
        if(!reply && downstream.to.sin_port==0)
          downstream.to = from;
        if(reply ? downstream.to.sin_port==0 : from.sin_port!=downstream.to.sin_port)
          throw std::runtime_error("Unexpected relay peer");
        auto& path = reply ? downstream : upstream;
        (reply ? serverBytes : clientBytes) += uint64_t(n);
        const unsigned seq = ++path.received;
        if(seq%10==7) {
          ++lost;
          continue;
          }
        // Hold the fourth packet longer so a following packet can overtake it.
        pending.push_back({&path,seq,tick+(seq%10==4 ? 12u : 2u),{buffer,buffer+n}});
        }

      for(auto it=pending.begin();it!=pending.end();) {
        if(it->due>tick) {
          ++it;
          continue;
          }
        auto& path = *it->path;
        const bool duplicate = it->seq%10==9;
        const int size = int(it->bytes.size());
        for(int i=0;i<(duplicate ? 2 : 1);++i)
          if(sendto(socket.fd,it->bytes.data(),size,0,reinterpret_cast<sockaddr*>(&path.to),sizeof(path.to))!=size)
            throw std::runtime_error("Cannot forward relay datagram");
        ++delayed;
        if(duplicate)
          ++duplicated;
        if(it->seq<path.highestSent)
          ++reordered;
        else
          path.highestSent = it->seq;
        it = pending.erase(it);
        }
      }

    uint64_t serverBytes=0, clientBytes=0;
    unsigned delayed=0, lost=0, reordered=0, duplicated=0;

  private:
#ifdef _WIN32
    using AddressSize = int;
    struct Socket {
      SOCKET fd = ::socket(AF_INET,SOCK_DGRAM,0);
      ~Socket() { closesocket(fd); }
      } socket;
#else
    using AddressSize = socklen_t;
    struct Socket {
      int fd = ::socket(AF_INET,SOCK_DGRAM,0);
      ~Socket() { close(fd); }
      } socket;
#endif
    struct Path {
      sockaddr_in to{};
      unsigned received=0, highestSent=0;
      } upstream, downstream;
    struct Packet {
      Path* path;
      unsigned seq, due;
      std::vector<char> bytes;
      };
    uint16_t localPort=0;
    unsigned tick=0;
    std::vector<Packet> pending;
  };
