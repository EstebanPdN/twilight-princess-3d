#include "frame_telemetry.hpp"
#include "clock.hpp"
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <unistd.h>

using namespace dusk::native;

int main() {
    FrameTelemetryRow row{};
    row.frame = UINT32_MAX;
    std::memcpy(row.stage, "12345678", 8);
    row.room = -128;
    row.phase = 255;
    row.loop = 1;
    row.paint = 199;
    row.pace = 27000;
    row.gpuLists = row.gpuCopies = UINT16_MAX;
    row.gpuIdle = 5000;
    row.gpuJobs = 190;
#if defined(DUSK_PICA_GAME_DRAW) && defined(DUSK_GAME_DIAGNOSTICS)
    BusyWindows windows;
    std::uint32_t idle[]{UINT32_MAX-7,0,0,0};
    auto& n=row.native;
    windows.observe(n,1,idle,13,1000000);
    assert(n.busyUs[0]==-1 && n.wallUs==0);
    idle[0]=8; idle[2]=20; idle[3]=64;
    windows.observe(n,16385,idle,13,1000000);
    assert(n.wallUs==16384 && n.busyUs[0]==12288 && n.busyUs[1]==11264 && n.busyUs[2]==0);
    windows.observe(n,32769,idle,5,1000000);
    assert(n.busyUs[0]==-1 && n.wallUs==0);
    idle[0]+=200;
    windows.observe(n,49153,idle,5,1000000);
    assert(n.busyUs[0]==-1 && n.busyUs[1]==16384 && n.busyUs[2]==-1);
    n.triangles=UINT32_MAX;
    n.omitted=7;
    n.queueWaitUs=2200;
    n.banksOpened=2;n.bankBytes=16385;n.bankPrepareUs=2987;n.bankUploadUs=2900;
    n.audioSubmitted=20;n.audioCompleted=17;n.audioUnderruns=3;
    n.gpuIdleFirstUs=6400;n.gpuIdleLastUs=470;n.firstDrawUs=2100;n.firstListUs=5300;
    row.harness.sdRead10us=245;
#endif
    const auto file = std::tmpfile();
    assert(file && writeFrameTelemetryRows(file, std::span(&row, 1)));
    std::rewind(file);
    std::array<char, 1024> header{}, line{};
    assert(std::fgets(header.data(), header.size(), file));
    assert(std::fgets(line.data(), line.size(), file));
#if defined(DUSK_PICA_GAME_DRAW) && defined(DUSK_GAME_DIAGNOSTICS)
    const std::string headings(header.data()), values(line.data());
    assert(std::count(headings.begin(),headings.end(),',') == std::count(values.begin(),values.end(),','));
    assert(headings.ends_with(",sd_reads,sd_read_ms,creates,route_tick,ab_block,ab_state,view,prior_swap_vblanks,prior_swap_us,prior_swap_pending,banks_opened,bank_bytes,bank_prepare_us,bank_upload_us,audio_submitted,audio_completed,audio_underruns,clock_limit_10us,gpu_idle_first_us,gpu_idle_last_us,first_draw_us,first_list_us\n"));
    assert(values.ends_with(",4294967295,0,0,0,2200,0,0,0,0,7,0,0,16384,-1,16384,-1,0,2.45,0,0,-1,-1,-1,-1,-1,-1,2,16385,2987,2900,20,17,3,1073741823,6400,470,2100,5300\n"));
#else
    assert(!std::strcmp(line.data(),
        "4294967295,12345678,-128,0,255,0,0.01,0.00,1.99,0.00,0.00,270.00,0.00,0.00,"
        "0.00,0.00,0.00,0.00,0,0,0,0,0,1310.70,655.35,655.35,50.00,0.00,190\n"));
#endif
    assert(std::fgetc(file) == EOF);
    std::fclose(file);

    initializeFrameTelemetry();
    FrameTelemetryInput sample{};
    sample.frame = 11; sample.stage = "Ordon"; sample.room = -1;
    recordFrameTelemetry(sample);
    std::array<char, 1536> output{};
    auto length = formatRecentFrameTelemetry(output.data(), output.size(), 1);
    assert(length == std::strlen(output.data()) && length > std::strlen(header.data()));
    assert(std::strncmp(output.data(), header.data(), std::strlen(header.data())) == 0);
    // A short buffer must never expose the prefix of a truncated row.
    assert(formatRecentFrameTelemetry(output.data(), length, 1) == std::strlen(header.data()));
    assert(!std::strcmp(output.data(), header.data()));

    auto folder = (std::filesystem::temp_directory_path() / "dusklight-zone-frames-XXXXXX").string();
    auto* directory = mkdtemp(folder.data());
    assert(directory);
    auto path = std::filesystem::path(directory) / "frames.csv";
    setFrameTelemetryTag(2, 0);
    sample.frame = 12;
    sample.loopTicks = (nativeTickFrequency + 9) / 10;
    constexpr auto collection = telemetryCaptureOwner | telemetryCaptureWriter | telemetryFullDump;
    flagNextFrameTelemetry(collection);
    recordFrameTelemetry(sample);
    FrameTelemetryRow captured{};
    assert(copyRecentFrameTelemetry(std::span(&captured, 1)) == 1);
    assert(captured.flags == collection && captured.loop == 10000);
    TelemetryStats withCollection{};
    assert(frameTelemetryStats(2, -1, withCollection));
    assert(withCollection.frames == 1 && withCollection.flagged == 0 && withCollection.over50 == 1);
    TelemetryStats clean{};
    assert(!frameTelemetryStats(2, 0, clean, 0, telemetryDiagnosticFrame | collection));
    assert(clean.frames == 0 && clean.flagged == 1);
    assert(queueZoneFrameCsv(path.c_str(), 2));
    assert(!queueZoneFrameCsv(path.c_str(), 2));
    setFrameTelemetryTag(3, 0);
    for (unsigned frame = 13; frame <= 4112; ++frame) {
        sample.frame = frame;
        recordFrameTelemetry(sample);
    }
    std::array<FrameTelemetryRow,32> latest;
    assert(copyRecentFrameTelemetry(latest) == latest.size());
    for (unsigned i = 0; i < latest.size(); ++i) assert(latest[i].frame == 4081 + i);
    assert(writePendingZoneFrameCsv());
    std::ifstream csv(path);
    std::string text;
    assert(std::getline(csv,text) && text.starts_with("frame,"));
    assert(std::getline(csv,text) && text.starts_with("12,Ordon,-1,2,"));
    assert(!std::getline(csv,text));
    assert(queueZoneFrameCsv(directory, 2)); // Publishing over a directory fails.
    assert(!writePendingZoneFrameCsv() && writePendingZoneFrameCsv());
    std::filesystem::remove(std::string(directory) + ".tmp");
    // The final SD history takes several buffers. Verify both ends and an
    // open failure without touching the user's SD path.
    const auto previous=std::filesystem::current_path();
    std::filesystem::current_path(directory);
    const std::filesystem::path history="sdmc:/3ds/zeldatp/frames.csv";
    assert(std::filesystem::create_directories(history));
    assert(!writeFrameTelemetry(true));
    assert(std::filesystem::remove(history));
    assert(writeFrameTelemetry(true));
    assert(std::filesystem::file_size(history)>65536);
    std::ifstream all(history);
    assert(std::getline(all,text)&&text.starts_with("frame,"));
    unsigned lastFrame=0,lines=0;
    while(std::getline(all,text)){
        const auto id=unsigned(std::stoul(text));
        assert(!lines||id==lastFrame+1);
        lastFrame=id;++lines;
    }
    assert(lines>256&&lastFrame==4112);
    all.close();
    // The rows of a zone that went to a file of its own are not written twice: only the ordinary
    // sample (zone 0) and those of zone 3 are left once zone 5 has its file.
    setFrameTelemetryTag(5,0);
    for(unsigned frame=4113;frame<=4212;++frame){sample.frame=frame;recordFrameTelemetry(sample);}
    const auto steps=std::filesystem::path(directory)/"step.csv";
    assert(queueZoneFrameCsv(steps.c_str(),5)&&writePendingZoneFrameCsv());
    assert(writeFrameTelemetry(true));
    auto rows=[](const std::filesystem::path& file,unsigned from,unsigned to){
        std::ifstream in(file);std::string row;unsigned n=0;std::getline(in,row);
        while(std::getline(in,row)){const auto id=unsigned(std::stoul(row));if(id>=from&&id<=to)++n;}
        return n;
    };
    assert(rows(steps,4113,4212)==100&&rows(steps,0,4112)==0);
    assert(rows(history,4113,4212)==0&&rows(history,13,4112)>256);
    setFrameTelemetryTag(99,0);
    sample.frame=4213;
    // Exercise a stall of the size seen entering a populated scene.
    sample.loopTicks=(std::uint64_t(nativeTickFrequency)*111165+99999)/100000;
    sample.executionTicks=sample.paintTicks=sample.loopTicks;
    recordFrameTelemetry(sample);
    assert(copyRecentFrameTelemetry(std::span(&captured,1))==1);
    TelemetryStats longFrame{};
    assert(frameTelemetryStats(99,0,longFrame));
    assert(formatRecentFrameTelemetry(output.data(),output.size(),1)>0);
#if defined(DUSK_PICA_GAME_DRAW) && defined(DUSK_GAME_DIAGNOSTICS)
    assert(captured.loop==111165&&captured.execution==111165&&captured.paint==111165);
    assert(!longFrame.saturated&&longFrame.loopMax>1111.64f&&longFrame.loopMax<1111.66f);
    assert(std::strstr(output.data(),",1111.65,1111.65,1111.65,"));
#else
    assert(longFrame.saturated==1&&captured.loop==65535);
#endif
    std::filesystem::current_path(previous);
    std::filesystem::remove_all(directory);
}
