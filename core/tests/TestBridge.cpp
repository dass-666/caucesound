// Cauce Bridge 1.0 (misión de interoperabilidad): mapa General MIDI de la batería, manifiesto v2, stems por pieza de
// batería y selección de salidas. Evidencia con archivos reales escritos y vueltos a leer.
// Lo que NO demuestran: que FL Studio, Ableton, REAPER o FrostBitten los importen bien (eso se prueba a mano; ver
// docs/BRIDGE_ACCEPTANCE_WINDOWS.md). El lector MIDI independiente (mido) se usa en tools/bridge/check_pipeline.sh.
#include "Test.h"

#include "cs/Api.h"
#include "cs/Archive.h"
#include "cs/DrumMap.h"
#include "cs/Hash.h"
#include "cs/Instruments.h"
#include "cs/Session.h"
#include "cs/Smf.h"
#include "cs/Wav.h"

#include <nlohmann/json.hpp>

#include <chrono>
#include <cmath>
#include <map>
#include <set>
#include <thread>

using namespace cs;
using nlohmann::json;

namespace
{
constexpr int kSr = 48000;

struct Fx
{
    Engine engine;
    Session session { engine };
    std::string dir;
    explicit Fx (const std::string& name) { dir = cstest::tempDir (name); engine.prepare (kSr, 512); }
    json cmd (const json& q) { return json::parse (handleCommand (session, engine, q.dump())); }
};

json waitJob (Fx& f, const std::string& jobId)
{
    for (int i = 0; i < 120000; ++i)
    {
        const json j = f.cmd ({ { "cmd", "jobStatus" }, { "jobId", jobId } });
        const std::string st = j.value ("state", std::string());
        if (st == "done" || st == "failed" || st == "cancelled") return j;
        std::this_thread::sleep_for (std::chrono::milliseconds (2));
    }
    return {};
}

struct Package
{
    std::map<std::string, std::string> bytes;
    json manifest;
    bool has (const std::string& n) const { return bytes.count (n) > 0; }
    AudioData wav (const std::string& n) const
    {
        AudioData a;
        std::string err;
        const std::string& b = bytes.at (n);
        if (! readWavFromMemory ((const uint8_t*) b.data(), b.size(), a, err, nullptr)) cstest::fail (__FILE__, __LINE__, n + ": " + err);
        return a;
    }
};

Package openPackage (const std::string& path)
{
    Package p;
    std::vector<ZipInfo> entries;
    std::string err;
    if (! listStoredZip (path, entries, err)) { cstest::fail (__FILE__, __LINE__, "zip: " + err); return p; }
    for (const auto& e : entries)
    {
        std::string b;
        if (! readStoredZipEntry (path, e, b)) cstest::fail (__FILE__, __LINE__, "no se lee " + e.name);
        p.bytes[e.name] = std::move (b);
    }
    if (p.has ("manifest.json")) p.manifest = json::parse (p.bytes["manifest.json"], nullptr, false);
    return p;
}

json exportPackage (Fx& f, const std::string& zip, json extra)
{
    json q = { { "cmd", "exportDaw" }, { "path", zip }, { "bits", 32 } };
    q.update (extra);
    const json st = f.cmd (q);
    if (! st.value ("ok", false)) return st;
    return waitJob (f, st.value ("jobId", std::string()));
}

TrackModel drumsWithState (const std::string& state, const std::string& preset = "")
{
    TrackModel t;
    t.id = "d1"; t.name = "Drums"; t.kind = "drums";
    t.instrument.type = "cs.drums"; t.instrument.state = state; t.instrument.preset = preset;
    return t;
}
} // namespace

TEST (drum_map_uses_the_trap_kit_names_to_reach_the_general_midi_notes_requested)
{
    // Kit 0 = «Trap»: Kick 808, Snare, Clap, Closed Hat, Open Hat, Rim, Cowbell, Tom.
    const DrumMap m = resolveDrumMap (drumsWithState (R"({"kit":0})"));
    CHECK (m.source == "kit" && m.kitId == "trap" && m.namesKnown);
    const int expect[8] = { 36, 38, 39, 42, 46, 37, 56, 45 };
    const char* roles[8] = { "kick", "snare", "clap", "hat_closed", "hat_open", "rim", "cowbell", "tom" };
    CHECK (m.lanes.size() == 8);
    for (int i = 0; i < 8; ++i)
    {
        CHECK_MSG (m.lanes[(size_t) i].gmNote == expect[i], m.lanes[(size_t) i].name + " -> " + std::to_string (m.lanes[(size_t) i].gmNote));
        CHECK (m.lanes[(size_t) i].role == roles[i]);
        CHECK (m.lanes[(size_t) i].match == "exact");
        CHECK (m.lanes[(size_t) i].internalNote == kDrumBaseNote + i);
        CHECK (! m.lanes[(size_t) i].gmName.empty());
    }
    CHECK (m.gmNoteFor (kDrumBaseNote + 3) == 42 && m.gmNoteFor (60) == 60 && m.gmNoteFor (kDrumBaseNote + 8) == kDrumBaseNote + 8);
    // Nombres del estándar General MIDI nivel 1 (canal 10).
    CHECK (gmDrumName (36) == "Bass Drum 1" && gmDrumName (38) == "Acoustic Snare" && gmDrumName (39) == "Hand Clap");
    CHECK (gmDrumName (42) == "Closed Hi-Hat" && gmDrumName (46) == "Open Hi-Hat" && gmDrumName (37) == "Side Stick");
    CHECK (gmDrumName (56) == "Cowbell" && gmDrumName (45) == "Low Tom" && gmDrumName (35) == "Acoustic Bass Drum" && gmDrumName (81) == "Open Triangle");
    CHECK (gmDrumName (34).empty() && gmDrumName (82).empty());
}

TEST (drum_map_every_builtin_kit_gets_distinct_notes_and_never_depends_on_lane_position)
{
    const auto& kits = drumKits();
    CHECK (kits.size() >= 11);
    bool snapSeen = false, cowbellMovedOrAbsent = false;
    for (size_t k = 0; k < kits.size(); ++k)
    {
        const DrumMap m = resolveDrumMap (drumsWithState ("{\"kit\":" + std::to_string (k) + "}"));
        CHECK_MSG (m.namesKnown && m.kitId == kits[k].id, kits[k].id);
        std::set<int> notes;
        for (const auto& l : m.lanes)
        {
            CHECK_MSG (! l.name.empty() && l.name == kits[k].laneNames[(size_t) l.lane], kits[k].id + ": nombre");
            CHECK_MSG (notes.insert (l.gmNote).second, kits[k].id + ": nota repetida " + std::to_string (l.gmNote));
            if (l.match == "unmapped") CHECK_MSG (l.gmNote >= kFirstUnmappedNote && l.gmName.empty(), kits[k].id + "/" + l.name);
            else CHECK_MSG (l.gmNote >= 35 && l.gmNote <= 81 && ! l.gmName.empty(), kits[k].id + "/" + l.name);
            snapSeen = snapSeen || l.role == "snap";
        }
        // La primera pieza de todos los kits es un bombo: siempre 36.
        CHECK_MSG (m.lanes[0].gmNote == 36 && m.lanes[0].role == "kick", kits[k].id);
        if (kits[k].id == "cauce_trap")
        {
            // «Snap» comparte la función de palmas con «Clap»: la palma exacta gana y el chasquido, que General MIDI no
            // tiene, va a una nota sin definir (no suena como otra pieza por casualidad).
            CHECK (m.lanes[2].gmNote == 39 && m.lanes[2].match == "exact");
            CHECK (m.lanes[6].role == "snap" && m.lanes[6].match == "unmapped" && m.lanes[6].gmNote >= kFirstUnmappedNote);
            cowbellMovedOrAbsent = true;
        }
        if (kits[k].id == "cauce_jazz")
        {
            CHECK (m.lanes[3].gmNote == 51 && m.lanes[3].match == "exact");       // Ride
            CHECK (m.lanes[5].gmNote == 37 && m.lanes[5].role == "rim");          // Cross-stick = Side Stick
            CHECK (m.lanes[6].match == "unmapped");                                 // Brush: sin equivalente en GM
        }
        if (kits[k].id == "reggaeton") CHECK (m.lanes[5].gmNote == 65 && m.lanes[6].gmNote == 66); // Timbal Hi/Lo
        if (kits[k].id == "cauce_dembow") CHECK (m.lanes[1].role == "snare" && m.lanes[1].match == "approximate"); // «Snare + Rim»
    }
    CHECK (snapSeen && cowbellMovedOrAbsent);
    // La función se deduce del nombre, no de la posición: el mismo nombre en otro carril da la misma nota.
    CHECK (drumRoleFromName ("Closed Hat") == "hat_closed" && drumRoleFromName ("Open Hat") == "hat_open");
    CHECK (drumRoleFromName ("Custom Thing") == "unknown"); // «tom» dentro de otra palabra no cuenta
    CHECK (drumRoleFromName ("Low Tom") == "tom" && drumRoleFromName ("Güira") == "guiro" && drumRoleFromName ("Kick 808") == "kick");
}

TEST (drum_map_without_kit_identity_never_invents_names_or_general_midi_equivalences)
{
    // Estado sin kit conocido (instrumento personalizado, paquete no instalado, estado vacío).
    for (const std::string& state : { std::string ("{}"), std::string (""), std::string ("{\"sampleKit\":\"paquete-que-no-existe:kit\"}"), std::string ("{\"kit\":99}"), std::string ("no es json") })
    {
        const DrumMap m = resolveDrumMap (drumsWithState (state));
        CHECK_MSG (! m.namesKnown && m.source == "unknown", state);
        std::set<int> notes;
        for (const auto& l : m.lanes)
        {
            CHECK (l.name == "Carril " + std::to_string (l.lane + 1) && l.nameSource == "fallback" && l.role == "unknown");
            CHECK (l.match == "unmapped" && l.gmNote >= kFirstUnmappedNote && l.gmName.empty());
            CHECK (notes.insert (l.gmNote).second);
        }
    }
    // Un preset de pista con el id de un kit sirve de respaldo cuando el estado no lo trae (proyectos antiguos).
    const DrumMap fromPreset = resolveDrumMap (drumsWithState ("{}", "cauce_boombap"));
    CHECK (fromPreset.namesKnown && fromPreset.kitId == "cauce_boombap" && fromPreset.lanes[3].gmNote == 42);
}

TEST (bridge_midi_writes_general_midi_drums_without_touching_timing_velocity_or_melodic_tracks)
{
    Fx f ("bridge_midi");
    CHECK (f.session.createProject (f.dir + "/p", "midi gm", kSr, "trap").ok);
    CHECK (f.cmd ({ { "cmd", "setTempo" }, { "bpm", 92.5 } }).value ("ok", false));
    const ProjectModel m = f.session.model();
    const SmfExport raw = writeSmf (m);                 // MIDI interno (36 + carril), como antes de Cauce Bridge
    const SmfOptions gmOpt;
    const SmfExport gm = writeSmf (m, {}, &gmOpt);
    SmfParsed pr, pg;
    std::string err;
    CHECK_MSG (parseSmf (raw.bytes, pr, err), err);
    CHECK_MSG (parseSmf (gm.bytes, pg, err), err);
    CHECK (raw.totalNotes == gm.totalNotes && raw.tracks.size() == gm.tracks.size() && pr.tracks.size() == pg.tracks.size());
    CHECK_NEAR (pg.bpm, 92.5, 0.001);
    CHECK (pg.numerator == m.beatsPerBar && pg.denominator == 4 && pg.division == kPpq);
    int drumTracks = 0, melodic = 0;
    for (size_t i = 0; i < gm.tracks.size(); ++i)
    {
        const auto& info = gm.tracks[i];
        const TrackModel* t = m.findTrack (info.trackId);
        CHECK (t != nullptr);
        if (! t) continue;
        const SmfParsedTrack& a = pr.tracks.at ((size_t) raw.tracks[i].index);
        const SmfParsedTrack& b = pg.tracks.at ((size_t) info.index);
        CHECK (a.name == b.name && a.notes.size() == b.notes.size() && info.notes == raw.tracks[i].notes);
        if (info.drums)
        {
            ++drumTracks;
            const DrumMap dm = resolveDrumMap (*t);
            CHECK (info.channel == 9 && info.drumMapping == "gm" && raw.tracks[i].drumMapping == "internal");
            std::set<int> gmKeys;
            for (size_t n = 0; n < a.notes.size(); ++n)
            {
                CHECK (a.notes[n].tick == b.notes[n].tick && a.notes[n].length == b.notes[n].length && a.notes[n].velocity == b.notes[n].velocity);
                CHECK (b.notes[n].key == dm.gmNoteFor (a.notes[n].key) && b.notes[n].channel == 9);
                gmKeys.insert (b.notes[n].key);
            }
            // Cada nota que aparece es una de las 8 notas de la tabla (nada se pierde ni se inventa).
            std::set<int> table;
            for (const auto& l : dm.lanes) table.insert (l.gmNote);
            for (int k : gmKeys) CHECK (table.count (k) == 1);
            CHECK (gmKeys.count (36) == 1); // el bombo existe y es la 36
        }
        else
        {
            ++melodic;
            for (size_t n = 0; n < a.notes.size(); ++n) CHECK (a.notes[n].tick == b.notes[n].tick && a.notes[n].key == b.notes[n].key && a.notes[n].length == b.notes[n].length && a.notes[n].velocity == b.notes[n].velocity);
            CHECK (info.channel != 9 && info.programChange == -1); // por defecto, sin Program Change
        }
    }
    CHECK (drumTracks >= 1 && melodic >= 1);

    // Program Change: solo si se pide, solo en pistas melódicas con categoría conocida, y la sugerencia no es una promesa.
    SmfOptions pc; pc.programChange = true;
    const SmfExport withPc = writeSmf (m, {}, &pc);
    SmfParsed pp;
    CHECK_MSG (parseSmf (withPc.bytes, pp, err), err);
    int written = 0;
    for (const auto& info : withPc.tracks)
    {
        const TrackModel* t = m.findTrack (info.trackId);
        const int sug = t ? suggestedGmProgram (*t) : -1;
        CHECK (info.programChange == (info.drums ? -1 : sug));
        if (info.programChange >= 0) ++written;
        CHECK (pp.tracks.at ((size_t) info.index).notes.size() == (size_t) info.notes);
    }
    CHECK (written >= 1);
    CHECK (suggestedGmProgram (drumsWithState ("{}")) == -1);
}

TEST (bridge_manifest_v2_lists_every_track_in_order_and_always_names_the_drum_lanes)
{
    Fx f ("bridge_manifest");
    CHECK (f.session.createProject (f.dir + "/p", "Mi Canción", kSr, "reggaeton").ok);
    const auto bus = f.session.addTrack ("Reverb", "bus");
    CHECK (bus.ok);
    const auto before = toJson (f.session.model());
    const json done = exportPackage (f, f.dir + "/m.zip", { { "mode", "wet" }, { "drumStems", true } });
    CHECK_MSG (done.value ("state", std::string()) == "done", done.dump());
    CHECK (toJson (f.session.model()) == before); // exportar no cambia el proyecto
    const Package p = openPackage (f.dir + "/m.zip");
    const json& mf = p.manifest;
    // Compatibilidad: todo lo del formato 1 sigue donde estaba.
    CHECK (mf.value ("format", std::string()) == "cauce-daw" && mf.value ("formatVersion", 0) == 2);
    for (const char* k : { "stems", "mix", "midi", "project", "skipped", "notTranslated", "alignment", "song", "mode", "generator", "createdUtc" }) CHECK_MSG (mf.contains (k), k);
    CHECK (mf["bridge"].value ("name", std::string()) == "Cauce Bridge Package" && mf.value ("generatorVersion", std::string()).size() > 3);
    const json& song = mf["song"];
    CHECK (song["timeSignature"].value ("numerator", 0) == 4 && song["timeSignature"].value ("denominator", 0) == 4);
    CHECK (song.value ("startFrame", -1) == 0 && song.value ("framesPerFile", (Frame) 0) == song.value ("frames", (Frame) -1) && song.value ("sampleRate", 0) == kSr);
    CHECK (! song.value ("id", std::string()).empty() && song.value ("bpm", 0.0) > 0);

    // Lista ordenada de pistas, con identificadores estables.
    const ProjectModel m = f.session.model();
    CHECK (mf["tracks"].size() == m.tracks.size());
    for (size_t i = 0; i < m.tracks.size(); ++i)
    {
        const json& tj = mf["tracks"][i];
        CHECK (tj.value ("order", 0) == (int) i + 1 && tj.value ("trackId", std::string()) == m.tracks[i].id && tj.value ("kind", std::string()) == m.tracks[i].kind);
        CHECK (tj.contains ("volumeDb") && tj.contains ("pan") && tj.contains ("muted") && tj.contains ("solo") && tj.contains ("instrument") && tj.contains ("inserts") && tj.contains ("sends"));
        for (const auto& af : tj["audioFiles"]) CHECK (p.has (af.value ("file", std::string())));
    }
    // Batería: siempre 8 nombres no vacíos y el mapa interno/externo, aunque la pista no guarde preset (defecto laneNames).
    int drumJson = 0;
    for (const auto& tj : mf["midi"]["tracks"])
    {
        if (! tj.value ("drums", false)) continue;
        ++drumJson;
        CHECK (tj["laneNames"].size() == 8);
        for (const auto& n : tj["laneNames"]) CHECK (n.is_string() && ! n.get<std::string>().empty());
        CHECK (tj.value ("drumMapping", std::string()) == "gm" && tj["drumMap"]["lanes"].size() == 8 && tj.value ("channel", 0) == 10);
        std::set<int> used;
        for (const auto& l : tj["drumMap"]["lanes"])
        {
            CHECK (l.value ("internalNote", 0) == 36 + l.value ("lane", -1) && l.value ("midiNote", -1) == l.value ("gmNote", -2));
            CHECK (used.insert (l.value ("gmNote", 0)).second);
            CHECK (l.value ("match", std::string()) == "exact" || l.value ("match", std::string()) == "approximate" || l.value ("match", std::string()) == "unmapped");
        }
    }
    CHECK (drumJson >= 1);
    CHECK (mf["midi"].value ("drumChannel", 0) == 10 && mf["midi"].value ("drumMapping", std::string()) == "gm" && ! mf["midi"].value ("programChangeWritten", true));
    int hashed = 0;
    for (const auto& s : mf["stems"]) { CHECK (p.has (s.value ("file", std::string()))); CHECK (sha256Hex (p.bytes.at (s.value ("file", std::string()))) == s.value ("sha256", std::string())); ++hashed; }
    CHECK (hashed >= 5);
    // Los nombres de la tabla de kit coinciden con los del kit real de la plantilla.
    for (const auto& t : m.tracks)
        if (t.kind == "drums")
            for (const auto& tj : mf["midi"]["tracks"])
                if (tj.value ("trackId", std::string()) == t.id) CHECK (tj["laneNames"][1].get<std::string>() == resolveDrumMap (t).lanes[1].name);
}

TEST (bridge_drum_stems_sum_to_the_dry_drum_track_and_stay_out_of_the_mix_sum)
{
    Fx f ("bridge_drumstems");
    CHECK (f.session.createProject (f.dir + "/p", "Piezas", kSr, "trap").ok);
    CHECK (f.session.setMasterDb (-2.0f).ok);
    std::string drums;
    for (const auto& t : f.session.model().tracks) if (t.kind == "drums") { drums = t.id; break; }
    CHECK (! drums.empty());
    const json done = exportPackage (f, f.dir + "/dry.zip", { { "mode", "dry" }, { "drumStems", true } });
    CHECK_MSG (done.value ("state", std::string()) == "done", done.dump());
    const Package p = openPackage (f.dir + "/dry.zip");
    const Frame frames = p.manifest["song"].value ("frames", (Frame) 0);
    std::vector<double> sumL ((size_t) frames, 0.0), sumR ((size_t) frames, 0.0);
    int laneStems = 0;
    std::set<int> lanes;
    AudioData parent;
    for (const auto& s : p.manifest["stems"])
    {
        const AudioData a = p.wav (s.value ("file", std::string()));
        CHECK (a.numFrames() == frames && a.sampleRate == kSr);
        if (s.value ("role", std::string()) == "track" && s.value ("trackId", std::string()) == drums) parent = a;
        if (s.value ("role", std::string()) != "drumLane") continue;
        ++laneStems;
        CHECK (s.value ("parentTrackId", std::string()) == drums && ! s.value ("inMix", true) && s.value ("excludeFromSum", false));
        CHECK (s.value ("file", std::string()).rfind ("stems/drums/", 0) == 0);
        CHECK (! s.value ("laneName", std::string()).empty() && s.value ("gmNote", 0) >= 35);
        lanes.insert (s.value ("lane", -1));
        for (Frame i = 0; i < frames; ++i) { sumL[(size_t) i] += a.channels[0][(size_t) i]; sumR[(size_t) i] += a.channels[1][(size_t) i]; }
    }
    CHECK_MSG (laneStems >= 5, std::to_string (laneStems));
    CHECK ((int) lanes.size() == laneStems && parent.numFrames() == frames);
    double worst = 0, peak = 0;
    for (Frame i = 0; i < frames; ++i)
    {
        worst = std::max (worst, std::fabs (sumL[(size_t) i] - (double) parent.channels[0][(size_t) i]));
        worst = std::max (worst, std::fabs (sumR[(size_t) i] - (double) parent.channels[1][(size_t) i]));
        peak = std::max (peak, (double) std::fabs (parent.channels[0][(size_t) i]));
    }
    MEASURE ("suma de %d piezas de batería frente al stem limpio de la batería: diferencia máxima %.2e (pico %.3f)", laneStems, worst, peak);
    CHECK (peak > 0.1 && worst < 2e-5);

    // Con efectos y con las piezas añadidas: la suma de los stems «inMix» sigue siendo la mezcla (no se duplica nada).
    const json wet = exportPackage (f, f.dir + "/wet.zip", { { "mode", "wet" }, { "drumStems", true } });
    CHECK_MSG (wet.value ("state", std::string()) == "done", wet.dump());
    const Package w = openPackage (f.dir + "/wet.zip");
    const Frame wf = w.manifest["song"].value ("frames", (Frame) 0);
    std::vector<double> total ((size_t) wf, 0.0);
    int summed = 0, lanesWet = 0;
    for (const auto& s : w.manifest["stems"])
    {
        if (s.value ("role", std::string()) == "drumLane") ++lanesWet;
        if (! s.value ("inMix", false) || s.value ("excludeFromSum", false)) continue;
        const AudioData a = w.wav (s.value ("file", std::string()));
        for (Frame i = 0; i < wf; ++i) total[(size_t) i] += a.channels[0][(size_t) i];
        ++summed;
    }
    const AudioData mix = w.wav (w.manifest["mix"].value ("file", std::string()));
    const double master = dbToGain (-2.0f);
    double worstMix = 0;
    for (Frame i = 0; i < wf; ++i) worstMix = std::max (worstMix, std::fabs (total[(size_t) i] * master - (double) mix.channels[0][(size_t) i]));
    MEASURE ("prueba de nulo con piezas de batería añadidas: %d stems sumados, diferencia máxima %.2e", summed, worstMix);
    CHECK (summed >= 4 && lanesWet >= 5 && worstMix < 2e-5);
}

TEST (bridge_export_options_choose_what_goes_into_the_package)
{
    Fx f ("bridge_options");
    CHECK (f.session.createProject (f.dir + "/p", "Opciones", kSr, "hiphop").ok);
    auto listing = [&] (const std::string& name, json extra, std::string* error = nullptr) -> Package
    {
        const json done = exportPackage (f, f.dir + "/" + name, extra);
        if (done.value ("state", std::string()) != "done") { if (error) *error = done.value ("error", done.value ("state", std::string())); return {}; }
        return openPackage (f.dir + "/" + name);
    };
    auto count = [] (const Package& p, const char* prefix) { int n = 0; for (const auto& [k, v] : p.bytes) if (k.rfind (prefix, 0) == 0) ++n; return n; };

    const Package full = listing ("full.zip", { { "drumStems", true } });
    CHECK (count (full, "stems/") > 5 && count (full, "mix/") == 1 && count (full, "midi/") == 1 && count (full, "project/") == 1 && full.has ("manifest.json"));
    const Package noStems = listing ("nostems.zip", { { "stems", false }, { "drumStems", false } });
    CHECK (count (noStems, "stems/") == 0 && count (noStems, "mix/") == 1 && count (noStems, "midi/") == 1 && noStems.manifest["stems"].empty());
    const Package onlyDrums = listing ("onlydrums.zip", { { "stems", false }, { "drumStems", true }, { "mix", false }, { "midi", false }, { "project", false } });
    CHECK (count (onlyDrums, "stems/drums/") >= 5 && count (onlyDrums, "stems/") == count (onlyDrums, "stems/drums/") && ! onlyDrums.has ("midi/") && count (onlyDrums, "mix/") == 0);
    const Package onlyMidi = listing ("onlymidi.zip", { { "stems", false }, { "mix", false }, { "project", false } });
    CHECK (count (onlyMidi, "midi/") == 1 && count (onlyMidi, "stems/") == 0 && count (onlyMidi, "mix/") == 0 && onlyMidi.manifest["mix"].is_null());
    const Package noMidi = listing ("nomidi.zip", { { "midi", false } });
    CHECK (count (noMidi, "midi/") == 0 && noMidi.manifest["midi"].is_null() && count (noMidi, "stems/") > 0);
    std::string err;
    const Package nothing = listing ("nothing.zip", { { "stems", false }, { "mix", false }, { "midi", false }, { "project", false } }, &err);
    CHECK (nothing.bytes.empty());
    const json refused = exportPackage (f, f.dir + "/nothing2.zip", { { "stems", false }, { "mix", false }, { "midi", false }, { "project", false } });
    CHECK (! refused.value ("ok", true) && refused.value ("error", std::string()).find ("nada que exportar") != std::string::npos);
    // 16, 24 y 32 bits siguen funcionando.
    for (int bits : { 16, 24, 32 })
    {
        const Package b = listing ("b" + std::to_string (bits) + ".zip", { { "bits", bits }, { "stems", false }, { "midi", false }, { "project", false } });
        CHECK (b.manifest["mix"].value ("bitDepth", 0) == bits);
    }
}
