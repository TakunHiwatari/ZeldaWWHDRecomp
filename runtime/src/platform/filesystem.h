#pragma once
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <sys/stat.h>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
namespace host {
inline int64_t file_tell(FILE* file) {
 return ftello(file);
}
// Writes a file's buffered data and asks the system to put it on the disk (before a rename makes it
// the real file). False: the data may not be complete.
inline bool flush_file(FILE* file) {
 if(std::fflush(file)!=0)return false;
 return fsync(fileno(file))==0;
}
inline int file_seek(FILE* file,uint64_t offset,int origin) {
 return fseeko(file,(off_t)offset,origin);
}
}
