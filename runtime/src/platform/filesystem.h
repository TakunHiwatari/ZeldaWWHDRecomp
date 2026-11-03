#pragma once
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <sys/stat.h>
#include <dirent.h>
namespace host {
inline int64_t file_tell(FILE* file) {
 return ftello(file);
}
inline int file_seek(FILE* file,uint64_t offset,int origin) {
 return fseeko(file,(off_t)offset,origin);
}
}
