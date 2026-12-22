#include <F4SE/Impl/PCH.h>
#include <F4SE/API.h>
#include <F4SE/Interfaces.h>
#include <F4SE/Version.h>
#include <REL/Trampoline.h>
#include <cmath>
#include <cstring>

#include <RE/B/BSScaleformManager.h>
#include <RE/B/BGSEntryPoint.h>
#include <RE/B/BGSObjectInstance.h>
#include <RE/T/TESObjectWEAP.h>
#include <Scaleform/G/GFx_Value.h>
namespace {
constexpr auto name = "MetricWeaponRange";
bool supported(const F4SE::QueryInterface* api)
{
    return api && !api->IsEditor() && api->RuntimeVersion() == F4SE::RUNTIME_1_10_163
        && api->F4SEVersion() == REL::Version{0,6,23,0};
}

struct Site {
    uintptr_t offset, original;
    unsigned char opcode = 0xE8;
    uintptr_t address() const { return REL::Offset(offset).address(); }
    bool valid() const
    {
        auto p = reinterpret_cast<const unsigned char*>(address());
        int32_t delta;
        std::memcpy(&delta,p+1,4);
        if (*p == opcode && offset + 5 + delta == original) return true;
        REX::ERROR("Incompatible instruction at RVA {:X}, expected branch to {:X}. No hooks installed.", offset, original);
        return false;
    }
};

constexpr float unitsPerMetre = 69.99125f;
constexpr float displayScale = 0.0468f;
using Item = RE::BGSObjectInstance;
using Key = RE::BSFixedStringCS;
using Value = Scaleform::GFx::Value;
constexpr auto falloffLabel = "有效射程 (m)";

struct Ranges {
    float displayed{};
    float start{};
    bool decreases{};
    bool isGun{};
};

// OG 1.10.163: mirror 661DD0 using the live weights (3729EB8/3729ED0).
// Fallout4.esm sets them to 0 and 0.0468. Both 661DD0 and damage
// function 661AC0 use entry point 8D, once per evaluation. Read the
// preview's instance (+D0/+D4/+E0), or the form's data at +198.
Ranges measure(const Item* item)
{
    if (!item->object) return {};
    using Data = RE::TESObjectWEAP::InstanceData;
    const auto* weapon = static_cast<const RE::TESObjectWEAP*>(item->object);
    const Data* data = item->instanceData ?
        static_cast<const Data*>(item->instanceData.get()) : &weapon->weaponData;
    if (data->type != RE::WEAPON_TYPE::kGun) return {};
    static REL::Relocation<RE::Actor**> player{REL::ID(303410)}; // 661DE5
    static REL::Relocation<const float*> minWeight{REL::ID(679928)};
    static REL::Relocation<const float*> maxWeight{REL::ID(1337328)};
    float mult = 1.0f;
    if (*player) {
        RE::BGSEntryPoint::HandleEntryPoint(RE::BGSEntryPoint::ENTRY_POINT::kModGunRangeMult,
            *player, item, &mult);
    }
    const float start = data->minRange * mult;
    const float end = data->maxRange * mult;
    const float shown = (end * *maxWeight + start * *minWeight) / displayScale / unitsPerMetre;
    return {shown, start / unitsPerMetre, data->outOfRangeDamageMult < 1.0f, true};
}

// The range sort comparator needs only the original scalar.
float metres(const Item* item)
{
    static REL::Relocation<float (*)(const Item*)> range{REL::ID(1324037)};
    return range(item) / displayScale / unitsPerMetre;
}

// Paired calls in the same UI function. Never retain borrowed item pointers.
struct Comparison { Ranges viewed, baseline; };
thread_local Comparison card;
thread_local Ranges pip;
float cardRange(const Item* item) { card = {measure(item), {}}; return card.viewed.displayed; }
float baselineRange(const Item* item) { card.baseline = measure(item); return card.baseline.displayed; }
float pipRange(const Item* item) { pip = measure(item); return pip.displayed; }

// AEE194 -> AF17C0 builds a new GFx row, then pushes it to the card.
// The three stack floats are difference and the two rating bounds.
void cardRows(Value* rows, Value* scratch, const Key* key, Value* value,
              float difference, float low, float high)
{
    static REL::Relocation<decltype(&cardRows)> add{REL::Offset(0xAF17C0)};
    const auto pair = card;
    if (!pair.viewed.isGun) return;
    add(rows, scratch, key, value, difference, low, high);
    if (!pair.viewed.decreases) return;
    const Key text(falloffLabel);
    Value extra, number(static_cast<double>(pair.viewed.start));
    const float delta = pair.baseline.decreases ? pair.viewed.start - pair.baseline.start : 0.0f;
    add(rows, &extra, &text, &number, delta, low, high);
}

// C0EAAC -> C0F460 appends a numeric item to the Pip-Boy array.
void* pipRows(void* owner, const Key* key, float value, void* rows)
{
    static REL::Relocation<decltype(&pipRows)> add{REL::Offset(0xC0F460)};
    const auto range = pip;
    // OG C0EAB1 starts the next stat without consuming the return value.
    if (!range.isGun) return nullptr;
    auto* original = add(owner, key, value, rows);
    if (range.decreases) {
        const Key text(falloffLabel);
        add(owner, &text, range.start, rows);
    }
    return original;
}

// C17F10 looks up each numeric row by name before comparing it.
void pipCompare(const Key* key, void* viewed, void* equipped)
{
    static REL::Relocation<decltype(&pipCompare)> compare{REL::Offset(0xC17F10)};
    compare(key, viewed, equipped);
    const Key text(falloffLabel);
    compare(&text, viewed, equipped);
}

void label(F4SE::MessagingInterface::Message* msg)
{
    if (msg->type != F4SE::MessagingInterface::kGameDataReady || !msg->data) return;
    auto* manager = RE::BSScaleformManager::GetSingleton();
    auto* translator = manager ? manager->GetTranslator() : nullptr;
    if (!translator) {
        REX::ERROR("Scaleform translator missing at GameDataReady. Metric values have no unit label.");
        return;
    }
    // OG static initializer 2A8F2B0 creates the shared $rng key.
    auto& map = translator->translator.translationMap;
    auto it = map.find(RE::BSFixedStringWCS(L"$rng"));
    if (it == map.end()) {
        REX::ERROR("Missing $rng translation. Metric values have no unit label.");
    } else {
        it->second = L"最大射程 (m)";
        REX::INFO("Maximum range label applied to $rng");
    }
    translator->Release();
}

bool install()
{
    constexpr Site viewed{0xAEE104,0x661DD0}, baseline{0xAEE120,0x661DD0},
        sort{0xB0B42E,0x661DD0}, inventory{0xC0EA97,0x661DD0},
        cardWrite{0xAEE194,0xAF17C0}, pipWrite{0xC0EAAC,0xC0F460},
        compare{0xC10143,0xC17F10};
    for (auto site : {viewed,baseline,sort,inventory,cardWrite,pipWrite,compare})
        if (!site.valid()) return false;
    if (!F4SE::GetMessagingInterface()->RegisterListener(label)) {
        REX::ERROR("Cannot register the metric label listener");
        return false;
    }
    auto& hooks = REL::GetTrampoline();
    hooks.write_call<5>(viewed.address(),cardRange);
    hooks.write_call<5>(baseline.address(),baselineRange);
    hooks.write_call<5>(sort.address(),metres);
    hooks.write_call<5>(inventory.address(),pipRange);
    hooks.write_call<5>(cardWrite.address(),cardRows);
    hooks.write_call<5>(pipWrite.address(),pipRows);
    hooks.write_call<5>(compare.address(),pipCompare);
    return true;
}
}

extern "C" __declspec(dllexport) bool F4SEPlugin_Query(const F4SE::QueryInterface* api, F4SE::PluginInfo* info)
{
    *info = {F4SE::PluginInfo::kVersion, name, 4};
    return supported(api);
}

extern "C" __declspec(dllexport) bool F4SEPlugin_Load(const F4SE::LoadInterface* api)
{
    if (!supported(api)) return false;
    F4SE::Init(api, F4SE::InitInfo{.trampoline=true, .trampolineSize=256, .hook=false});
    if (!install()) return false;
    REX::INFO("{} 1.1.2 installed on 1.10.163", name);
    return true;
}
