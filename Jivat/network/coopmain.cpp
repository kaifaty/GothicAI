#include "coopworld.h"
#include "session.h"

#include <chrono>
#include <cstdio>
#include <sstream>
#include <stdexcept>
#include <thread>
#ifdef _WIN32
#include "utils/windowsargs.h"
#else
#include <poll.h>
#include <unistd.h>
#endif

using namespace Jivat::Network;
using namespace std::chrono_literals;

namespace {
using Clock = std::chrono::steady_clock;

// The launcher owns stdin. Losing that pipe ends the session like a normal exit.
struct Commands {
  std::string buffer;
  bool eof = false;

  std::string next() {
    auto end = buffer.find('\n');
    if(end==std::string::npos) {
      char chunk[8192];
#ifdef _WIN32
      auto pipe = GetStdHandle(STD_INPUT_HANDLE);
      DWORD count = 0;
      if(PeekNamedPipe(pipe,nullptr,0,nullptr,&count,nullptr)) {
        if(!count)
          return {};
        if(!ReadFile(pipe,chunk,sizeof(chunk),&count,nullptr))
          count = 0;
        }
#else
      pollfd pipe{STDIN_FILENO,POLLIN,0};
      if(poll(&pipe,1,0)<=0)
        return {};
      auto count = read(STDIN_FILENO,chunk,sizeof(chunk));
#endif
      if(count<=0) {
        eof = true;
        return "LEAVE";
        }
      buffer.append(chunk,size_t(count));
      end = buffer.find('\n');
      if(buffer.size()>16384)
        throw std::invalid_argument("Invalid command length");
      if(end==std::string::npos)
        return {};
      }
    auto line = buffer.substr(0,end);
    buffer.erase(0,end+1);
    return line;
    }
  };

template<size_t N>
void decode(std::string_view text,std::array<uint8_t,N>& bytes) {
  auto digit = [](char c) {
    if(c>='0' && c<='9') return c-'0';
    if(c>='a' && c<='f') return c-'a'+10;
    throw std::invalid_argument("Invalid hexadecimal data");
    };
  if(text.size()!=2*N)
    throw std::invalid_argument("Invalid field length");
  for(size_t i=0;i<N;++i)
    bytes[i] = uint8_t(16*digit(text[2*i])+digit(text[2*i+1]));
  }

std::string encode(const Invitation& ticket,const std::string& address) {
  constexpr char digits[] = "0123456789abcdef";
  std::string result = address+"-"+std::to_string(ticket.participant)+"-";
  for(auto b:ticket.token) {
    result += digits[b>>4];
    result += digits[b&15];
    }
  return result;
  }

struct Roster {
  uint8_t known = 0;
  uint8_t online = 0;
  uint32_t seconds = 0;
  bool operator==(const Roster&) const = default;
  };

uint8_t bit(unsigned id) { return uint8_t(1u<<(id-1)); }

void report(const char* state,const char* reason="",unsigned self=0,Roster roster={},const std::string& code={},unsigned request=0) {
  std::ostringstream json;
  json << "COOP {\"state\":\"" << state << "\",\"reason\":\"" << reason << "\",\"self\":" << self << ",\"seconds\":" << roster.seconds << ",\"players\":[";
  bool first = true;
  for(unsigned i=1;i<=4;++i) {
    if(!(roster.known & bit(i))) continue;
    if(!first) json << ',';
    first = false;
    json << "{\"id\":" << i << ",\"online\":" << ((roster.online&bit(i)) ? "true" : "false") << "}";
    }
  json << "]";
  if(request)
    json << ",\"request\":" << request;
  if(!code.empty())
    json << ",\"invitation\":\"" << code << "\"";
  json << "}\n";
  std::fputs(json.str().c_str(),stdout);
  std::fflush(stdout);
  }

void serve(Commands& commands,const std::string& package,const std::string& save,
           const std::string& address,unsigned self,const std::string& publicAddress,Compatibility build) {
  if(self<1 || self>4)
    throw std::invalid_argument("Invalid character");
  Host server(address,3,build);
  CoopWorld world(package);
  if(!world.join(self))
    throw std::runtime_error("Cannot assign host");
  Roster roster{bit(self),bit(self)};
  auto start = Clock::now(), previous = start, publish = start;
  bool ready = false;
  while(true) {
    auto now = Clock::now();
    server.tick(std::chrono::duration<double>(now-start).count());
    Roster next{roster.known,bit(self)};
    for(int slot=0;slot<3;++slot) {
      auto id = server.participant(slot);
      if(!id || id>4 || id==self) continue;
      if(!(roster.online&bit(id)) && !world.join(id))
        throw std::runtime_error("Cannot assign guest");
      next.known |= bit(id);
      next.online |= bit(id);
      }
    for(unsigned id=1;id<=4;++id)
      if((roster.online&bit(id)) && !(next.online&bit(id)))
        world.leave(id);
    const auto dt = std::chrono::duration_cast<std::chrono::milliseconds>(now-previous);
    previous += dt;
    world.tick(uint64_t(dt.count()));
    next.seconds = world.elapsed();
    if(next!=roster || (!ready && server.ready())) {
      ready = server.ready();
      roster = next;
      report("hosting","",self,roster);
      publish = now;
      }
    if(now>=publish) {
      for(int slot=0;slot<3;++slot) {
        auto id = server.participant(slot);
        if(id) {
          Packet packet{{uint8_t(id),roster.known,roster.online},7};
          for(unsigned n=0;n<4;++n)
            packet.bytes[3+n] = uint8_t(roster.seconds>>(8*n));
          server.send(slot,packet);
          }
        }
      publish = now+100ms;
      }
    const auto line = commands.next();
    if(line=="LEAVE") {
      try {
        world.save(save);
        report("closed","saved");
        return;
        }
      catch(const std::exception&) {
        report("hosting","save_failed",self,roster);
        if(commands.eof) throw;
        }
      }
    else if(line.starts_with("INVITE ")) {
      std::istringstream invite(line.substr(7));
      unsigned id = 0, request = 0;
      if(!(invite >> id >> request) || !request) continue;
      if(!ready || id<1 || id>4 || (roster.online&bit(id)))
        report("hosting",roster.online==15 ? "full" : "invalid",self,roster,{},request);
      else
        report("hosting","",self,roster,encode(server.invite(id,publicAddress),publicAddress),request);
      }
    std::this_thread::sleep_for(10ms);
    }
  }

void visit(Commands& commands,const std::string& address,const std::string& code,Compatibility build) {
  const auto prefix = address+"-";
  if(!code.starts_with(prefix) || code.size()!=prefix.size()+2+4096 || code[prefix.size()+1]!='-')
    throw std::invalid_argument("Address does not match invitation");
  Invitation ticket{unsigned(code[prefix.size()]-'0'),{}};
  if(ticket.participant<1 || ticket.participant>4)
    throw std::invalid_argument("Invalid character");
  decode(std::string_view(code).substr(prefix.size()+2),ticket.token);
  Guest guest(ticket,build);
  Roster roster;
  const auto start = Clock::now();
  while(true) {
    if(commands.next()=="LEAVE")
      return report("closed","left");
    const auto now = Clock::now();
    switch(guest.tick(std::chrono::duration<double>(now-start).count())) {
      case Admission::Pending: break;
      case Admission::Accepted: {
        Packet packet;
        while(guest.receive(packet)) {
          if(packet.size!=7 || packet.bytes[0]!=ticket.participant)
            return report("error","invalid");
          Roster next{packet.bytes[1],packet.bytes[2]};
          for(unsigned n=0;n<4;++n)
            next.seconds |= uint32_t(packet.bytes[3+n])<<(8*n);
          if(next.seconds<roster.seconds) continue;
          if(next!=roster) {
            roster = next;
            report("connected","",ticket.participant,roster);
            }
          }
        break;
        }
      case Admission::InvalidInvitation: return report("error","invalid");
      case Admission::WrongProtocol: return report("error","protocol");
      case Admission::WrongPackages: return report("error","packages");
      case Admission::Full: return report("error","full");
      case Admission::DisconnectedByHost: return report("closed","host_closed");
      case Admission::TimedOut: return report("closed","timeout");
      case Admission::Disconnected: return report("closed","disconnected");
      }
    if(!roster.online && now-start>12s)
      return report("error","timeout");
    std::this_thread::sleep_for(10ms);
    }
  }
}

int main(int argc,char** argv) try {
  if(argc!=4)
    return 1;
#ifdef _WIN32
  const auto args = FileUtil::windowsArguments();
#else
  const auto args = argv;
#endif
  Runtime network;
  Compatibility build{1,{}};
  decode(args[3],build.packages);
  Commands commands;
  std::string line;
  while((line=commands.next()).empty())
    std::this_thread::sleep_for(10ms);
  std::istringstream input(line);
  std::string command,address,code;
  input >> command >> address >> code;
  std::string advertised;
  if(command=="HOST" && code.size()==1 && (input >> advertised))
    serve(commands,args[1],args[2],address,unsigned(code[0]-'0'),advertised,build);
  else if(command=="JOIN")
    visit(commands,address,code,build);
  else
    return 1;
  return 0;
  }
catch(const std::invalid_argument&) {
  report("error","invalid");
  return 1;
  }
catch(const std::exception&) {
  report("error","failed");
  return 1;
  }
