// Run a local tool with an argument vector, never through a shell. Drain bounded output fully.
#pragma once
#include <algorithm>
#include <array>
#include <cerrno>
#include <string>
#include <vector>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
namespace host {
struct ProcessResult { int code = -1; std::string output, error; };
inline ProcessResult run_process(const std::vector<std::string>& args,const std::string& directory={}) {
    ProcessResult result;
    if(args.empty()||args.front().empty()){result.error="empty tool command";return result;}
    for(const auto& arg:args)if(arg.find('\0')!=std::string::npos){result.error="invalid tool argument";return result;}
    if(directory.find('\0')!=std::string::npos){result.error="invalid tool working directory";return result;}
    constexpr size_t limit=1024*1024;
    std::array<char,4096> buffer;
    auto capture=[&](size_t count){result.output.append(buffer.data(),count);if(result.output.size()>limit)result.output.erase(0,result.output.size()-limit);};
    int pipefd[2];if(pipe(pipefd)){result.error="cannot create tool output pipe";return result;}
    fcntl(pipefd[0],F_SETFD,FD_CLOEXEC);fcntl(pipefd[1],F_SETFD,FD_CLOEXEC);
    posix_spawn_file_actions_t actions;posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions,STDIN_FILENO,"/dev/null",O_RDONLY,0);
    posix_spawn_file_actions_adddup2(&actions,pipefd[1],STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions,pipefd[1],STDERR_FILENO);
    posix_spawn_file_actions_addclose(&actions,pipefd[0]);
    posix_spawn_file_actions_addclose(&actions,pipefd[1]);
    if(!directory.empty()) {
#if (!defined(__ANDROID__))
        int error=posix_spawn_file_actions_addchdir_np(&actions,directory.c_str());
        if(error){posix_spawn_file_actions_destroy(&actions);close(pipefd[0]);close(pipefd[1]);result.error="cannot set tool working directory";return result;}
#else
        posix_spawn_file_actions_destroy(&actions);close(pipefd[0]);close(pipefd[1]);
        result.error="Package preparation tools are unavailable on this platform";return result;
#endif
    }
    std::vector<char*> argv;for(const auto& arg:args)argv.push_back(const_cast<char*>(arg.c_str()));argv.push_back(nullptr);
    pid_t pid=0;int error=posix_spawnp(&pid,argv[0],&actions,nullptr,argv.data(),environ);
    posix_spawn_file_actions_destroy(&actions);close(pipefd[1]);
    if(error){close(pipefd[0]);result.error="cannot start tool (error "+std::to_string(error)+")";return result;}
    for(;;){ssize_t count=read(pipefd[0],buffer.data(),buffer.size());
        if(count<0&&errno==EINTR)continue;if(count<=0)break;
        capture(size_t(count));
    }
    close(pipefd[0]);int status=0;
    while(waitpid(pid,&status,0)<0){if(errno==EINTR)continue;result.error="cannot wait for tool";return result;}
    result.code=WIFEXITED(status)?WEXITSTATUS(status):128+(WIFSIGNALED(status)?WTERMSIG(status):0);
    return result;
}
} // namespace host
