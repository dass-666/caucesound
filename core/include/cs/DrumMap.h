#pragma once
// Cauce Bridge: traducción de los carriles de batería de CAUCESOUND a General MIDI (solo en la exportación).
//
// Dentro de CAUCESOUND, la batería tiene 8 carriles y el carril n suena con la nota 36 + n (kDrumBaseNote). Eso es
// un detalle interno: cada kit pone una pieza distinta en cada carril (en «Cauce Trap» el carril 6 es «Snap», en
// «Trap» es «Cowbell»). Un kit General MIDI de otro programa asigna las piezas por nota, no por posición. Por eso la
// exportación NO copia la posición: identifica la función musical de cada carril por su NOMBRE (el que muestra la
// pantalla del Channel Rack) y la lleva a la nota GM de esa función.
//
// Nunca se inventa una equivalencia: un carril sin función conocida (p. ej. «Perc») queda marcado como «unmapped» y
// usa una nota que General MIDI no define (82 en adelante) para que no suene como otra pieza por casualidad.
// El motor y los proyectos guardados no cambian: esta tabla solo se consulta al exportar.
#include "cs/Project.h"

#include <string>
#include <vector>

namespace cs
{
constexpr int kFirstUnmappedNote = 82; // General MIDI nivel 1 define 35..81 en el canal 10

struct DrumLaneMap
{
    int lane = 0;
    std::string name;       // nombre visible del carril (nunca vacío: «Carril n» si no se conoce)
    std::string nameSource; // "kit" (tabla de kits integrados) | "pack" (manifiesto del paquete) | "fallback" (no se conoce)
    std::string role;       // kick | snare | clap | snap | hat_closed | hat_open | rim | cowbell | tom | crash | ride | ride_open
                            // | tambourine | shaker | timbal_hi | timbal_lo | timbal | conga | guiro | unknown
    int internalNote = 0;   // nota que usa CAUCESOUND (36 + carril)
    int gmNote = 0;         // nota que se escribe en el MIDI exportado
    std::string gmName;     // nombre de esa nota en General MIDI ("" si no está definida)
    std::string match;      // "exact" | "approximate" | "unmapped"
};

struct DrumMap
{
    std::string kitId, kitName;
    std::string source;     // "kit" | "pack" | "unknown"
    bool namesKnown = false;
    std::vector<DrumLaneMap> lanes; // siempre 8
    // Nota GM para una nota interna (36..43); cualquier otra nota se devuelve igual (no hay carril que traducir).
    int gmNoteFor (int internalKey) const;
};

// Mapa de una pista de batería. Lee el kit del estado del instrumento ("kit" = índice del kit integrado, "sampleKit" =
// «paquete:instrumento» de un paquete de sonidos) y, si falta, el preset de la pista.
DrumMap resolveDrumMap (const TrackModel& track);

// Función musical a partir del nombre de un carril («Closed Hat» -> hat_closed). Expuesta para las pruebas.
std::string drumRoleFromName (const std::string& laneName);
// Nombre General MIDI de una nota del canal 10 (35..81); "" si no está definida.
std::string gmDrumName (int note);
} // namespace cs
