#pragma once
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>

namespace dusk::native {
// Rows arrive in contiguous groups. Reuse one file and one optional
// buffer per group. The caller checks finish() before accepting a zone.
class MeasurementRows {
    const char* root;
    const char* current{};
    std::FILE* out{};
    char* buffer{};
    bool ok=true;
    void closeFile(){
        if(out){
            if(std::ferror(out))ok=false;
            if(std::fclose(out)!=0)ok=false;
            out=nullptr;
        }
        current=nullptr;
    }
public:
    explicit MeasurementRows(const char* dir):root(dir){}
    MeasurementRows(const MeasurementRows&)=delete;
    MeasurementRows& operator=(const MeasurementRows&)=delete;
    ~MeasurementRows(){closeFile();std::free(buffer);}
    // name and root are stable throughout the export (literal and tour.dir).
    void add(const char* name,const char* header,const char* row){
        if(!ok)return;
        if(!out||std::strcmp(name,current)){
            closeFile();
            if(!ok)return;
            char path[160];
            const int length=std::snprintf(path,sizeof path,"%s/%s",root,name);
            if(length<1||std::size_t(length)>=sizeof path){ok=false;return;}
            struct stat st{};
            const bool exists=stat(path,&st)==0;
            if(!exists&&errno!=ENOENT){ok=false;return;}
            out=std::fopen(path,"ab");
            if(!out){ok=false;return;}
            current=name;
            constexpr unsigned size=8192;
            if(!buffer)buffer=static_cast<char*>(std::malloc(size));
            if(buffer)std::setvbuf(out,buffer,_IOFBF,size);
            if((!exists||!st.st_size)&&std::fputs(header,out)<0)ok=false;
        }
        if(ok&&std::fputs(row,out)<0)ok=false;
    }
    bool finish(){closeFile();return ok;}
};
}
