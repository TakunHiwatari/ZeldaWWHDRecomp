#pragma once
#include <cstdint>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>
#include <cstdlib>
#include <pthread.h>
#include <sys/mman.h>
#include <unistd.h>
#include <dlfcn.h>
#include <sys/resource.h>
#include <sys/syscall.h>
namespace host {
inline void with_autorelease_pool(void (*fn)()) { fn(); }
inline void with_autorelease_pool(void (*fn)(void*), void* context) { fn(context); }
// The native call is synchronous: captured references remain valid and no heap
// allocation or callable lifetime extension is needed. Exceptions propagate.
template<class Fn> void with_autorelease_pool(Fn&& fn) {
 auto call = [&] { fn(); };
 with_autorelease_pool([](void* context) {
  (*static_cast<decltype(call)*>(context))();
 }, &call);
}
inline thread_local std::string thread_label;
// Diagnostic only, and called first thing in thread entry functions where an
// escaping exception would terminate the process: never throws, and the OS name
// is set without heap allocation (an exhausted allocator only loses the label).
inline void set_thread_name(const char* name) noexcept {
 try { thread_label=name; } catch(...) { thread_label.clear(); }
 char text[16]; snprintf(text,sizeof text,"%s",name); // Linux limit: 15 bytes + NUL.
 pthread_setname_np(pthread_self(),text);
}
// Game and render threads: keep them on fast cores and ahead of background work. macOS: QoS
// user-interactive (the default QoS let macOS park them on efficiency cores). Windows: above-normal
// priority and no power throttling (hybrid P/E-core CPUs otherwise move busy threads to E-cores).
// Linux: a small nice boost where the process may raise priority (needs CAP_SYS_NICE; otherwise a
// logged failure). WWHD_NO_QOS=1 leaves the thread untouched on every platform.
inline void boost_thread_priority() {
 if(getenv("WWHD_NO_QOS")) return;
 if(setpriority(PRIO_PROCESS,(id_t)syscall(SYS_gettid),-5)==-1) {
  const int error=errno;
  std::fprintf(stderr,"[thread priority] thread=%s operation=setpriority error=%d\n",thread_label.c_str(),error);
 }
}
// Background compile and prefetch threads: below the game, so its own threads always win. macOS: QoS utility.
// Windows: below-normal priority. Linux and Android: nice +10 for this thread (raising nice needs no privilege).
// WWHD_NO_QOS=1 leaves the thread untouched on every platform.
inline void lower_thread_priority() {
 if(getenv("WWHD_NO_QOS")) return;
 if(setpriority(PRIO_PROCESS,(id_t)syscall(SYS_gettid),10)==-1) {
  const int error=errno;
  std::fprintf(stderr,"[thread priority] thread=%s operation=lower_setpriority error=%d\n",thread_label.c_str(),error);
 }
}
inline void get_thread_name(char* out,size_t size) {
 if(!size)return;
 snprintf(out,size,"%s",thread_label.empty()?"host":thread_label.c_str());
}
inline uintptr_t executable_base() {
 static int anchor;
 Dl_info info{}; return dladdr(&anchor,&info)?(uintptr_t)info.dli_fbase:0;
}
inline std::string executable_path() {
 char path[4096];ssize_t n=readlink("/proc/self/exe",path,sizeof path);return n>0?std::string(path,n):std::string();
}
inline size_t page_size() {
 return (size_t)getpagesize();
}
inline bool memory_touched(void* p,size_t bytes) {
 // Linux mincore reports residency, not whether a swapped-out page contains data.
 // Scan the mapped region to preserve every byte; this is slower than macOS/Windows.
 (void)p;(void)bytes;return true;
}
inline bool replace_file(const std::string& from,const std::string& to) {
 return rename(from.c_str(),to.c_str())==0;
}
// Portable mode (release packages): a file "portable.txt" next to the executable keeps every
// per-user file (settings, controls, save states, shader caches) in "user" next to the executable's
// folder (<folder>/bin/wwhd -> <folder>/user) instead of the user's Library / AppData / .config.
// Without the marker (source builds) nothing changes.
inline std::string exe_dir() {
 static const std::string dir=[]{
  std::string p;
  char buf[4096]; ssize_t n=readlink("/proc/self/exe",buf,sizeof buf-1); if(n>0) p.assign(buf,(size_t)n);
  size_t s=p.find_last_of("/\\");
  return s==std::string::npos?std::string():p.substr(0,s);
 }();
 return dir;
}
inline const std::string& portable_user_dir() {
 static const std::string dir=[]{
  if(const char* override=std::getenv("WWHD_USER_DIR"))return std::string(override);
  std::string e=exe_dir();
  if(e.empty()) return std::string();
  FILE* f=fopen((e+"/portable.txt").c_str(),"rb");
  if(!f) return std::string();
  fclose(f);
  size_t s=e.find_last_of("/\\");
  return (s==std::string::npos?e:e.substr(0,s))+"/user";
 }();
 return dir;
}
inline bool portable() { return !portable_user_dir().empty(); }
// Shared Linux/Android XDG resolution; Android supplies its external app config root.
inline std::string xdg_config_dir(const char* xdg, const char* home) {
 if(xdg)return std::string(xdg)+"/wwhd";
 return std::string(home?home:".")+"/.config/wwhd";
}
inline std::string config_dir() {
 if(const char* override=getenv("WWHD_USER_DIR"))return override;
 if(portable()) return portable_user_dir();
 return xdg_config_dir(getenv("XDG_CONFIG_HOME"),getenv("HOME"));
}
}
