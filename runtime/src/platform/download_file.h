// A streaming download owns a new file and removes partial data on every failure.
#pragma once
#include "../exception_report.h"
#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <fcntl.h>
#include <unistd.h>

namespace host {
class DownloadFile {
    std::filesystem::path path_;
    FILE* file_=nullptr;
    uint64_t limit_,written_=0;
    bool complete_=false;
public:
    DownloadFile(const std::filesystem::path& path,uint64_t limit):path_(path),limit_(limit) {
        if(!limit)exception_report::raise("Invalid download size limit");
        int fd=open(path.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);
        if(fd<0)exception_report::raise("Cannot create download file");
        file_=fdopen(fd,"wb");
        if(!file_)close(fd);
        if(!file_){std::error_code error;std::filesystem::remove(path_,error);exception_report::raise("Cannot open download file");}
    }
    DownloadFile(const DownloadFile&)=delete;
    DownloadFile& operator=(const DownloadFile&)=delete;
    ~DownloadFile(){if(file_)std::fclose(file_);if(!complete_){std::error_code error;std::filesystem::remove(path_,error);}}
    void append(const void* data,size_t bytes) {
        if(!file_||complete_)exception_report::raise("Download file is closed");
        if(bytes>limit_-written_)exception_report::raise("Download exceeds size limit");
        if(bytes&&std::fwrite(data,1,bytes,file_)!=bytes)exception_report::raise("Cannot write download file");
        written_+=bytes;
    }
    void finish() {
        if(!file_||complete_)exception_report::raise("Download file is closed");
        auto file=file_;file_=nullptr;
        if(std::fclose(file)!=0)exception_report::raise("Cannot finish download file");
        complete_=true;
    }
    uint64_t size()const{return written_;}
};
} // namespace host
