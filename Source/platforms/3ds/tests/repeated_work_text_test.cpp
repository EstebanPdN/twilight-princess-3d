#include "repeated_work.hpp"

// The text of a message id (dMeter2Info_c::getStringKanji): the prompts ask every tick.
namespace message_text {
#define SAFE_STRCPY(to, from) std::strcpy(to, from)
#define TEXT_SPAN char*
#define JKRGetTypeResource(type, name, archive) (g_archiveReads++, g_archive)
struct JMSMesgEntry_c {
    u32 string_offset;
    u16 message_id;
    u8 rest[14];
};
static_assert(sizeof(JMSMesgEntry_c) == 0x14);
struct bmg_section_t {
    u32 magic, size;
};
struct bmg_header_t {
    u8 bytes[0x20];
};
struct JMSMesgInfo_c {
    bmg_section_t header;
    u16 entry_num, entry_size;
    u8 padding[4];
    JMSMesgEntry_c entries[1];
};
struct Archive {
    void removeResourceAll() {}
};
u8* g_archive;
unsigned g_archiveReads;
Archive* dComIfGp_getMsgDtArchive(int) {
    static Archive archive;
    return &archive;
}
struct dMeter2Info_c {
    void* mMsgResource;
    void getStringKanji(u32 i_stringID, TEXT_SPAN o_string, JMSMesgEntry_c* i_msgEntry);
};
namespace original {
struct dMeter2Info_c : message_text::dMeter2Info_c {
    void getStringKanji(u32 i_stringID, TEXT_SPAN o_string, JMSMesgEntry_c* i_msgEntry);
};
#include "cut_kanji.inc"
}  // namespace original
namespace console {
struct dMeter2Info_c : message_text::dMeter2Info_c {
    void getStringKanji(u32 i_stringID, TEXT_SPAN o_string, JMSMesgEntry_c* i_msgEntry);
};
#define DUSK_TARGET_3DS 1
#include "cut_kanji.inc"
#undef DUSK_TARGET_3DS
}  // namespace console

// A table with `count` ids in random order, each with a text of its own.
std::vector<u32> table(Random& r, unsigned count, std::vector<u16>& ids) {
    ids.resize(count);
    for (unsigned i = 0; i < count; i++) ids[i] = u16(i * 3 + 1);
    for (unsigned i = count; i > 1; i--) std::swap(ids[i - 1], ids[r.below(i)]);
    const unsigned infoSize = 0x10 + count * 0x14;
    std::vector<u32> words((0x20 + infoSize + 8 + count * 12) / 4 + 2);
    u8* bytes = reinterpret_cast<u8*>(words.data());
    auto* info = reinterpret_cast<JMSMesgInfo_c*>(bytes + 0x20);
    info->header.size = infoSize;
    info->entry_num = u16(count);
    char* text = reinterpret_cast<char*>(bytes + 0x20 + infoSize + 8);
    for (unsigned i = 0; i < count; i++) {
        info->entries[i].string_offset = i * 12;
        info->entries[i].message_id = ids[i];
        for (u8& b : info->entries[i].rest) b = u8(r.next());
        std::snprintf(text + i * 12, 12, "%x", unsigned(r.below(1u << 30)));
    }
    return words;
}

void check(unsigned runs) {
    unsigned long long asked = 0;
    for (unsigned seed = 1; seed <= runs; seed++) {
        Random r(seed);
        original::dMeter2Info_c a{};
        console::dMeter2Info_c b{};
        // Two tables in turn: what was found in one must not answer for the other.
        std::vector<u16> ids[2];
        std::vector<u32> tables[2] = {table(r, 1 + r.below(400), ids[0]), table(r, 1 + r.below(400), ids[1])};
        for (unsigned step = 0; step < 300; step++) {
            const unsigned which = step / 60 % 2;
            const bool resident = step % 7 != 0;
            g_archive = reinterpret_cast<u8*>(tables[which].data());
            a.mMsgResource = b.mMsgResource = resident ? g_archive : nullptr;
            // Mostly a few ids again and again, sometimes any, sometimes one that is not there.
            u32 id = ids[which][r.below(r.below(4) ? std::min<unsigned>(6, unsigned(ids[which].size()))
                                                  : unsigned(ids[which].size()))];
            if (r.below(16) == 0) id = r.below(2) ? id + 1 : id + 0x10000;
            char textA[64], textB[64];
            JMSMesgEntry_c entryA{}, entryB{};
            const bool entry = r.below(2);
            a.getStringKanji(id, textA, entry ? &entryA : nullptr);
            b.getStringKanji(id, textB, entry ? &entryB : nullptr);
            expect(std::strcmp(textA, textB) == 0, "message text", seed, id, step);
            expect(std::memcmp(&entryA, &entryB, sizeof(entryA)) == 0, "message entry", seed, id, step);
            asked++;
        }
    }
    std::printf("message texts: %llu asked, the same text and entry\n", asked);
}
}  // namespace message_text

int main(int argc, char** argv) {
    const unsigned runs = argc > 1 ? unsigned(std::strtoul(argv[1], nullptr, 10)) : 200;
    message_text::check(runs);
    return finish();
}
