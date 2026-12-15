#include "cs/DrumMap.h"

#include "cs/Instruments.h"
#include "cs/Midi.h"
#include "cs/Packs.h"
#include "cs/Smf.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <set>

namespace cs
{
using nlohmann::json;

namespace
{
const char* const kGmNames[47] = {
    "Acoustic Bass Drum", "Bass Drum 1", "Side Stick", "Acoustic Snare", "Hand Clap", "Electric Snare", "Low Floor Tom",
    "Closed Hi-Hat", "High Floor Tom", "Pedal Hi-Hat", "Low Tom", "Open Hi-Hat", "Low-Mid Tom", "Hi-Mid Tom", "Crash Cymbal 1",
    "High Tom", "Ride Cymbal 1", "Chinese Cymbal", "Ride Bell", "Tambourine", "Splash Cymbal", "Cowbell", "Crash Cymbal 2",
    "Vibraslap", "Ride Cymbal 2", "Hi Bongo", "Low Bongo", "Mute Hi Conga", "Open Hi Conga", "Low Conga", "High Timbale",
    "Low Timbale", "High Agogo", "Low Agogo", "Cabasa", "Maracas", "Short Whistle", "Long Whistle", "Short Guiro", "Long Guiro",
    "Claves", "Hi Wood Block", "Low Wood Block", "Mute Cuica", "Open Cuica", "Mute Triangle", "Open Triangle" };

std::string lower (const std::string& s)
{
    std::string o;
    for (unsigned char c : asciiText (s)) o.push_back ((char) std::tolower (c));
    return o;
}
bool has (const std::string& s, const char* w) { return s.find (w) != std::string::npos; }
// Palabra completa: «Low Tom» tiene «tom»; «Custom» no.
bool word (const std::string& s, const char* w)
{
    const std::string key = w;
    size_t pos = 0;
    while ((pos = s.find (key, pos)) != std::string::npos)
    {
        const bool l = pos == 0 || ! std::isalnum ((unsigned char) s[pos - 1]);
        const size_t e = pos + key.size();
        const bool r = e >= s.size() || ! std::isalnum ((unsigned char) s[e]) || (s[e] == 's' && (e + 1 >= s.size() || ! std::isalnum ((unsigned char) s[e + 1])));
        if (l && r) return true;
        pos += 1;
    }
    return false;
}

struct RoleInfo { const char* role; int note; bool exact; };
} // namespace

std::string gmDrumName (int note) { return note >= 35 && note <= 81 ? kGmNames[note - 35] : std::string(); }

std::string drumRoleFromName (const std::string& laneName)
{
    const std::string n = lower (laneName);
    if (has (n, "kick") || has (n, "bombo")) return "kick";
    if (has (n, "snare") || has (n, "caja")) return "snare";   // «Snare + Rim», «Brush Snare», «Snare + Clap»
    if (has (n, "clap") || has (n, "palma")) return "clap";
    if (has (n, "snap")) return "snap";
    if (word (n, "hat") || has (n, "hihat") || has (n, "hi-hat"))
        return has (n, "open") || has (n, "abiert") ? "hat_open" : "hat_closed";
    if (has (n, "cross") || has (n, "side stick") || has (n, "sidestick") || word (n, "rim")) return "rim";
    if (has (n, "cowbell") || has (n, "cencerro")) return "cowbell";
    if (has (n, "crash")) return "crash";
    if (has (n, "ride")) return has (n, "open") ? "ride_open" : "ride";
    if (has (n, "tambourine") || has (n, "pandereta")) return "tambourine";
    if (has (n, "shaker")) return "shaker";
    if (has (n, "timbal")) return has (n, " hi") ? "timbal_hi" : has (n, " lo") ? "timbal_lo" : "timbal";
    if (has (n, "conga")) return "conga";
    if (has (n, "guira")) return "guiro";
    if (word (n, "tom")) return "tom";
    return "unknown";
}

namespace
{
// Preferencias por función: nota GM y si es una equivalencia exacta (misma pieza) o aproximada (pieza parecida).
struct Pref { int note; bool exact; int alt; };
Pref prefFor (const std::string& role, const std::string& nameLower)
{
    const bool composite = has (nameLower, "+") || has (nameLower, "brush");
    if (role == "kick") return { 36, true, 35 };
    if (role == "snare") return { 38, ! composite, 40 };
    if (role == "clap") return { 39, true, -1 };
    if (role == "snap") return { 39, false, -1 };         // GM no tiene chasquido de dedos: la palma es lo más cercano
    if (role == "hat_closed") return { 42, has (nameLower, "closed"), 44 };
    if (role == "hat_open") return { 46, true, -1 };
    if (role == "rim") return { 37, true, -1 };
    if (role == "cowbell") return { 56, true, -1 };
    if (role == "tom") return { 45, true, 47 };
    if (role == "crash") return { 49, true, 57 };
    if (role == "ride") return { 51, true, 59 };
    if (role == "ride_open") return { 59, false, 53 };
    if (role == "tambourine") return { 54, true, -1 };
    if (role == "shaker") return { 70, false, 69 };       // Maracas: GM no define «shaker»
    if (role == "timbal_hi") return { 65, true, -1 };
    if (role == "timbal_lo") return { 66, true, -1 };
    if (role == "timbal") return { 65, false, 66 };
    if (role == "conga") return { 63, false, 64 };
    if (role == "guiro") return { 69, false, 73 };        // la güira dominicana: el raspador de metal más parecido es la cabasa
    return { -1, false, -1 };
}

std::vector<std::string> kitLaneNames (const json& st, DrumMap& out)
{
    // 1) Kit de un paquete de sonidos.
    if (st.contains ("sampleKit") && st["sampleKit"].is_string() && ! st["sampleKit"].get<std::string>().empty())
    {
        InstalledPack pack;
        PackInstrument inst;
        if (packLibrary().findInstrument (st["sampleKit"].get<std::string>(), pack, inst) && (int) inst.laneNames.size() >= 1)
        {
            out.source = "pack"; out.kitId = st["sampleKit"].get<std::string>(); out.kitName = inst.name;
            return inst.laneNames;
        }
        out.kitId = st["sampleKit"].get<std::string>();
        return {}; // paquete no instalado: no se inventan nombres
    }
    // 2) Kit integrado por índice.
    if (st.contains ("kit") && st["kit"].is_number())
    {
        const int k = st["kit"].get<int>();
        const auto& kits = drumKits();
        if (k >= 0 && k < (int) kits.size())
        {
            out.source = "kit"; out.kitId = kits[(size_t) k].id; out.kitName = kits[(size_t) k].name;
            return kits[(size_t) k].laneNames;
        }
    }
    return {};
}
} // namespace

int DrumMap::gmNoteFor (int key) const
{
    const int lane = key - kDrumBaseNote;
    if (lane < 0 || lane >= (int) lanes.size()) return key;
    return lanes[(size_t) lane].gmNote;
}

DrumMap resolveDrumMap (const TrackModel& track)
{
    DrumMap m;
    m.source = "unknown";
    std::vector<std::string> names;
    json st = json::object();
    try { if (! track.instrument.state.empty()) st = json::parse (track.instrument.state); } catch (...) { st = json::object(); }
    if (! st.is_object()) st = json::object();
    names = kitLaneNames (st, m);
    if (names.empty() && ! track.instrument.preset.empty())
    {
        const int k = drumKitIndex (track.instrument.preset);
        if (k >= 0) { m.source = "kit"; m.kitId = drumKits()[(size_t) k].id; m.kitName = drumKits()[(size_t) k].name; names = drumKits()[(size_t) k].laneNames; }
    }
    m.namesKnown = ! names.empty();

    m.lanes.resize (kDrumLanes);
    for (int i = 0; i < kDrumLanes; ++i)
    {
        DrumLaneMap& l = m.lanes[(size_t) i];
        l.lane = i; l.internalNote = kDrumBaseNote + i;
        const bool known = i < (int) names.size() && ! names[(size_t) i].empty();
        l.name = known ? names[(size_t) i] : "Carril " + std::to_string (i + 1);
        l.nameSource = known ? m.source : "fallback";
        l.role = known ? drumRoleFromName (l.name) : "unknown";
        l.match = "unmapped"; l.gmNote = 0;
    }

    // Asignación sin repetir notas: primero las equivalencias exactas, luego las aproximadas, y al final lo que no tiene
    // función conocida (o cuya nota ya la usa otro carril) va a las notas 82+, que General MIDI no define.
    std::set<int> used;
    auto assign = [&] (bool exactPass)
    {
        for (auto& l : m.lanes)
        {
            if (l.gmNote != 0 || l.role == "unknown") continue;
            const Pref p = prefFor (l.role, lower (l.name));
            if (p.note < 0 || p.exact != exactPass) continue;
            int note = -1;
            if (! used.count (p.note)) note = p.note;
            else if (p.alt >= 0 && ! used.count (p.alt)) note = p.alt;
            if (note < 0) continue;
            used.insert (note);
            l.gmNote = note; l.gmName = gmDrumName (note);
            l.match = p.exact && note == p.note ? "exact" : "approximate";
        }
    };
    assign (true);
    assign (false);
    int next = kFirstUnmappedNote;
    for (auto& l : m.lanes)
    {
        if (l.gmNote != 0) continue;
        while (used.count (next)) ++next;
        used.insert (next);
        l.gmNote = next++; l.gmName.clear(); l.match = "unmapped";
    }
    return m;
}
} // namespace cs
