
// Every nibble offset and several ADPCM block boundaries, compared with
// decoding from sample zero. Data and predictors are synthetic.
void CheckWaveSeek(const u8* input, unsigned samples, const s16* reference) {
    unsigned cases=0;
    for (unsigned start=1; start<samples-65; ++start) {
        for (bool loop : {false,true}) {
            JASWaveInfo info{};
            info.mWaveFormat=WAVE_FORMAT_ADPCM4;
            info.mSampleCount=samples;
            info.mLoopFlag=loop;
            info.mLoopStartSample=start;
            info.mLoopEndSample=samples;
            unsigned block=start&~15u;
            info.mpLast=block ? reference[block-1] : 0;
            info.mpPenult=block ? reference[block-2] : 0;
            JASDsp::TChannel voice{};
            ChannelAuxData aux{};
            voice.setWaveInfo(info,0,loop ? 1 : start);
            voice.mAramBaseAddress=input;
            assert(voice.mSamplePosition==start && voice.mEndSample==samples && voice.mWaveAramAddress==0);
            ResetChannel(voice,aux);
            FillDecodeBuf(voice,aux,64);
            assert(aux.decodeBufCount>=64);
            assert(!std::memcmp(aux.decoded(),reference+start,64*sizeof(s16)));
            ++cases;
        }
    }
    std::printf("PASS %u ADPCM seeks, including unaligned loop starts\n",cases);
}
