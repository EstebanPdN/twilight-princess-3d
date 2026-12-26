#include "generator/logic/world.hpp"
#include "generator/logic/area.hpp"
#include "generator/logic/item.hpp"
#include "generator/logic/location.hpp"
#include "rando_logic.hpp"
#include <stdexcept>
#include <unordered_map>

namespace dusk::rando::logic {
namespace {
using randomizer::logic::requirement::Requirement;
using randomizer::logic::requirement::Type;
using randomizer::logic::item::Item;
using World = randomizer::logic::world::World;
void emit(World& world, const Requirement& req, std::vector<Word>& code) {
    const auto& args = req._args;
    switch (req._type) {
    case Type::NOTHING: code.push_back(always); break;
    case Type::INVALID:
    case Type::IMPOSSIBLE: code.push_back(never); break;
    case Type::AND:
    case Type::OR:
        if (args.empty()) code.push_back(req._type == Type::AND ? always : never);
        for (size_t i = 0; i < args.size(); ++i) {
            emit(world, std::get<Requirement>(args[i]), code);
            if (i) code.push_back(req._type == Type::AND ? both : either);
        }
        break;
    case Type::COUNT:
    case Type::ITEM: {
        const auto id = std::get<Item*>(args.at(req._type == Type::COUNT ? 1 : 0))->GetID();
        if (id <= 0 || id >= bugs) throw std::runtime_error("Unknown logic item");
        code.push_back(id);
        code.push_back(req._type == Type::COUNT ? std::get<int>(args.front()) : 1);
        break;
    }
    case Type::GOLDEN_BUGS:
    case Type::HEARTS:
    case Type::DUNGEONS_COMPLETED:
        code.push_back(req._type == Type::HEARTS ? hearts : req._type == Type::GOLDEN_BUGS ? bugs : dungeons);
        code.push_back(std::get<int>(args.at(0)));
        break;
    case Type::EVENT:
        code.push_back(event);
        code.push_back(std::get<int>(args.at(0)));
        break;
    case Type::MACRO:
        emit(world, world.GetMacro(std::get<int>(args.at(0))), code);
        break;
    case Type::DAY: code.insert(code.end(), {form, day}); break;
    case Type::NIGHT: code.insert(code.end(), {form, night}); break;
    case Type::HUMAN_LINK: code.insert(code.end(), {form, human}); break;
    case Type::WOLF_LINK: code.insert(code.end(), {form, wolf}); break;
    case Type::TWILIGHT: code.insert(code.end(), {form, twilight}); break;
    }
}
}

std::vector<Word> compile(randomizer::logic::world::World& world) {
    static constexpr const char* names[] = {
#include "src/logic_names.inc"
    };
    std::vector<Word> code;
    if (world.Setting("Logic Rules") == "No Logic") return code;
    std::unordered_map<std::string, Word> indices;
    for (Word i = 0; i < std::size(names); ++i) indices.emplace(names[i], i);
    const auto& areas = world.GetAreaTable();
    if (areas.size() > maxAreas) throw std::runtime_error("Too many tracker areas");
    std::unordered_map<randomizer::logic::area::Area*, Word> ids;
    for (auto& [name, a] : areas) ids.emplace(a.get(), ids.size());
    code = {magic, Word(areas.size()), ids.at(world.GetRootArea()), Word(world.GetShadowCrystal()->GetID()),
            Word(std::size(names))};
    for (auto name : {"Forest Temple", "Goron Mines", "Lakebed Temple", "Arbiters Grounds",
                      "Snowpeak Ruins", "Temple of Time", "City in the Sky", "Palace of Twilight"})
        code.push_back(world.GetEventIndex(std::string("Can Complete ") + name));
    auto expression = [&](const Requirement& req) {
        const auto at = code.size();
        code.push_back(0);
        emit(world, req, code);
        const auto size = code.size() - at - 1;
        if (size > UINT16_MAX) throw std::runtime_error("Tracker requirement too large");
        code[at] = Word(size);
    };
    for (const auto& [name, a] : areas) {
        code.push_back(a->CanChangeTime() | (a->CanTransform() << 1));
        const int macro = a->GetTwilightCompletedMacroIndex();
        if (macro == -1) code.insert(code.end(), {1, always});
        else expression(world.GetMacro(macro));
    }
    const auto& masks = world.GetExitTimeFormCache();
    for (const auto& [name, a] : areas) {
        const auto source = ids.at(a.get());
        for (auto* e : a->GetEvents()) {
            code.insert(code.end(), {trigger, source, Word(e->GetEventIndex()), 0});
            expression(e->GetRequirement());
        }
        for (auto* e : a->GetExits()) {
            if (e->IsDisabled() || !e->GetConnectedArea()) continue;
            const auto mask = masks.contains(e) ? Word(masks.at(e)) : all;
            code.insert(code.end(), {door, source, ids.at(e->GetConnectedArea()), Word(mask)});
            expression(e->GetRequirement());
        }
        for (auto* loc : a->GetLocations()) {
            auto it = indices.find(loc->GetLocation()->GetName());
            if (it == indices.end()) continue;
            code.insert(code.end(), {check, source, it->second, 0});
            expression(loc->GetRequirement());
        }
    }
    code.push_back(finish);
    bool results[std::size(names)];
    if (code.size() > (1u << 19) || !evaluate(code, Inventory{}, results))
        throw std::runtime_error("Invalid tracker graph");
    return code;
}
} // namespace dusk::rando::logic
