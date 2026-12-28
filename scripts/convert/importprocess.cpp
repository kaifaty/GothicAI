#include "importprocess.h"

#include "utils/utf8path.h"

#include <stdexcept>
#include <cstdlib>
#include <system_error>

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#endif

namespace fs = std::filesystem;

fs::path ImportProcess::sibling(std::string_view name) {
  auto file=FileUtil::pathFromUtf8(name);
  if(file.empty() || file.has_parent_path() || file=="." || file=="..")
    throw std::runtime_error("invalid importer name");
#ifdef _WIN32
  std::wstring path(32768,L'\0');
  const DWORD size=GetModuleFileNameW(nullptr,path.data(),DWORD(path.size()));
  if(size==0 || size>=path.size())
    throw std::runtime_error("cannot locate content-convert");
  path.resize(size);
  const fs::path self(path);
  file+=L".exe";
#elif defined(__APPLE__)
  uint32_t size=0;
  _NSGetExecutablePath(nullptr,&size);
  std::vector<char> path(size);
  if(_NSGetExecutablePath(path.data(),&size)!=0)
    throw std::runtime_error("cannot locate content-convert");
  const auto self=fs::canonical(path.data());
#else
  const auto self=fs::read_symlink("/proc/self/exe");
#endif
  return self.parent_path()/file;
  }

#ifdef _WIN32
namespace {
  struct Handle {
    HANDLE value=nullptr;
    ~Handle() { if(value) CloseHandle(value); }
    };

  // Windows CRT doubles the backslashes preceding a quote, including the closing one.
  std::wstring quote(const fs::path& arg) {
    std::wstring result=L"\"";
    size_t slashes=0;
    for(wchar_t c:arg.native()) {
      if(c==L'\\') {
        ++slashes;
        continue;
        }
      result.append(c==L'"' ? 2*slashes+1 : slashes,L'\\');
      result+=c;
      slashes=0;
      }
    result.append(2*slashes,L'\\');
    return result+L'"';
    }
  }
#endif

std::string ImportProcess::run(const fs::path& program, const std::vector<fs::path>& args) {
  const auto label=FileUtil::pathToUtf8(program);
  if(!program.has_parent_path()) {
#ifdef _WIN32
    const auto* env=_wgetenv(L"PATH");
    constexpr auto delimiter=L';';
#else
    const auto* env=std::getenv("PATH");
    constexpr auto delimiter=':';
#endif
    if(env) {
      std::basic_string_view<fs::path::value_type> paths(env);
      while(!paths.empty()) {
        const auto end=paths.find(delimiter);
        const auto candidate=fs::path(paths.substr(0,end))/program;
        if(candidate.is_absolute() && fs::is_regular_file(candidate))
          return run(candidate,args);
        if(end==paths.npos) break;
        paths.remove_prefix(end+1);
        }
      }
    throw std::runtime_error("missing interpreter: "+label);
    }
  if(!fs::is_regular_file(program))
    throw std::runtime_error("missing importer: "+label);

  constexpr size_t limit=64*1024;
  std::string output;
  output.reserve(limit);
  bool oversized=false;
  char buffer[4096];
  // Drain even a malformed report. Waiting first can deadlock on a full pipe.
  auto consume=[&](size_t size) {
    if(size>limit-output.size())
      oversized=true;
    else if(!oversized)
      output.append(buffer,size);
    };
#ifdef _WIN32
  std::wstring command=quote(program);
  for(const auto& arg:args)
    command+=L" "+quote(arg);
  Handle reader, process;
  {
    Handle writer;
    SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES),nullptr,TRUE};
    if(!CreatePipe(&reader.value,&writer.value,&security,0) ||
       !SetHandleInformation(reader.value,HANDLE_FLAG_INHERIT,0))
      throw std::system_error(int(GetLastError()),std::system_category(),"importer pipe");
    STARTUPINFOW start{};
    start.cb=sizeof(start);
    start.dwFlags=STARTF_USESTDHANDLES;
    start.hStdInput=GetStdHandle(STD_INPUT_HANDLE);
    start.hStdOutput=writer.value;
    start.hStdError=GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION child{};
    if(!CreateProcessW(program.c_str(),command.data(),nullptr,nullptr,TRUE,0,nullptr,nullptr,&start,&child))
      throw std::system_error(int(GetLastError()),std::system_category(),label);
    CloseHandle(child.hThread);
    process.value=child.hProcess;
    }
  DWORD count=0;
  while(ReadFile(reader.value,buffer,sizeof(buffer),&count,nullptr))
    consume(count);
  const DWORD error=GetLastError();
  CloseHandle(reader.value);
  reader.value=nullptr;
  DWORD code=0;
  if(WaitForSingleObject(process.value,INFINITE)!=WAIT_OBJECT_0 || !GetExitCodeProcess(process.value,&code))
    throw std::system_error(int(GetLastError()),std::system_category(),label);
  if(error!=ERROR_BROKEN_PIPE)
    throw std::system_error(int(error),std::system_category(),"importer report");
#else
  std::vector<char*> argv{const_cast<char*>(program.c_str())};
  for(const auto& arg:args)
    argv.push_back(const_cast<char*>(arg.c_str()));
  argv.push_back(nullptr);
  auto* command=argv.data();
  int pipefd[2];
  if(pipe(pipefd)!=0)
    throw std::system_error(errno,std::generic_category(),"importer pipe");
  const pid_t child=fork();
  if(child==0) {
    close(pipefd[0]);
    if(pipefd[1]!=STDOUT_FILENO) {
      if(dup2(pipefd[1],STDOUT_FILENO)<0)
        _exit(126);
      close(pipefd[1]);
      }
    execv(command[0],command);
    _exit(127);
    }
  const int forkError=errno;
  close(pipefd[1]);
  if(child<0) {
    close(pipefd[0]);
    throw std::system_error(forkError,std::generic_category(),label);
    }
  int error=0;
  for(;;) {
    const auto count=read(pipefd[0],buffer,sizeof(buffer));
    if(count<0 && errno==EINTR)
      continue;
    if(count<=0) {
      if(count<0) error=errno;
      break;
      }
    consume(size_t(count));
    }
  close(pipefd[0]);
  int status=0;
  while(waitpid(child,&status,0)<0)
    if(errno!=EINTR)
      throw std::system_error(errno,std::generic_category(),label);
  if(error)
    throw std::system_error(error,std::generic_category(),"importer report");
  if(!WIFEXITED(status))
    throw std::runtime_error(label+" interrupted");
  const int code=WEXITSTATUS(status);
#endif
  if(code!=0)
    throw std::runtime_error(label+" exited with code "+std::to_string(code));
  if(oversized)
    throw std::runtime_error(label+" report exceeds 64 KiB");
  return output;
  }
