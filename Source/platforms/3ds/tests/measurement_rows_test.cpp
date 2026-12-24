#include "measurement_rows.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <string>

int main(int argc,char** argv){
    assert(argc==2);
    namespace fs=std::filesystem;
    const fs::path test=argv[1];
    std::ofstream(test/"sweep.csv").close();
    std::string expected="header\n";
    for(unsigned run=0;run<7;++run){
        dusk::native::MeasurementRows writer(argv[1]);
        for(unsigned n=0;n<30;++n){
            const auto row=std::to_string(100*run+n)+std::string(400,'x')+"\n";
            writer.add("ab.csv","header\n",row.c_str());
            expected+=row;
        }
        writer.add("sweep.csv","sector\n","4\n");
        assert(writer.finish());
    }
    auto read=[](const fs::path& path){
        std::ifstream f(path);
        return std::string(std::istreambuf_iterator<char>(f),{});
    };
    assert(read(test/"ab.csv")==expected);
    assert(read(test/"sweep.csv")=="sector\n4\n4\n4\n4\n4\n4\n4\n");
    dusk::native::MeasurementRows invalid(argv[1]);
    invalid.add("absent/ab.csv","header\n","row\n");
    assert(!invalid.finish());
    std::string tooLong(192,'y');
    dusk::native::MeasurementRows oversized(tooLong.c_str());
    oversized.add("ab.csv","header\n","row\n");
    assert(!oversized.finish());
}
