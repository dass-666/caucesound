package com.caucesound.app.data

import org.json.JSONArray
import org.json.JSONObject

const val SAMPLE_RATE = 48000

data class ClipState(
    val id: String,
    val sourceId: String,
    val name: String,
    val start: Long,
    val sourceOffset: Long,
    val length: Long,
    val fadeIn: Long,
    val fadeOut: Long,
    val gainDb: Float,
    val missing: Boolean,
) {
    val end: Long get() = start + length
}

data class TrackState(
    val id: String,
    val name: String,
    val volumeDb: Float,
    val pan: Float,
    val mute: Boolean,
    val solo: Boolean,
    val armed: Boolean,
    val color: Long,
    val clips: List<ClipState>,
    val inserts: List<InsertState> = emptyList(),
) {
    val eq: InsertState? get() = inserts.firstOrNull { it.type == Eq3.TYPE }
}

/** Efecto de una pista. params: valores actuales por id (del estado JSON que guarda el motor). */
data class InsertState(val id: String, val type: String, val bypass: Boolean, val params: Map<String, Float>) {
    fun param(id: String, default: Float): Float = params[id] ?: default
}

data class SourceState(val id: String, val frames: Long, val channels: Int, val origin: String)

data class ProjectState(
    val id: String,
    val name: String,
    val folder: String,
    val bpm: Double,
    val beatsPerBar: Int,
    val metronome: Boolean,
    val masterDb: Float,
    val recordLatencyOffset: Long,
    val tracks: List<TrackState>,
    val sources: Map<String, SourceState>,
    val dirty: Boolean,
    val canUndo: Boolean,
    val canRedo: Boolean,
    val recording: Boolean,
    val contentEnd: Long,
) {
    fun clip(id: String): Pair<TrackState, ClipState>? {
        for (t in tracks) for (c in t.clips) if (c.id == id) return t to c
        return null
    }
}

data class ProjectSummary(val folder: String, val name: String, val modifiedAt: Long, val tracks: Int, val error: String?)

data class CommandResult(val ok: Boolean, val id: String?, val error: String?, val raw: JSONObject)

object StateParser {
    fun result(json: String): CommandResult {
        val o = JSONObject(json)
        return CommandResult(
            o.optBoolean("ok", false),
            if (o.has("id")) o.getString("id") else null,
            if (o.has("error")) o.getString("error") else null,
            o,
        )
    }

    fun projects(json: String): List<ProjectSummary> {
        val arr = JSONObject(json).optJSONArray("projects") ?: JSONArray()
        return (0 until arr.length()).map {
            val p = arr.getJSONObject(it)
            ProjectSummary(
                p.getString("folder"), p.optString("name"), p.optLong("modifiedAt"), p.optInt("tracks"),
                if (p.has("error")) p.getString("error") else null,
            )
        }.sortedByDescending { it.modifiedAt }
    }

    /** Devuelve null si no hay proyecto abierto. */
    fun state(json: String): ProjectState? {
        val o = JSONObject(json)
        if (!o.optBoolean("open", false)) return null
        val p = o.getJSONObject("project")
        val missing = mutableSetOf<String>()
        o.optJSONArray("missingClips")?.let { for (i in 0 until it.length()) missing += it.getString(i) }
        val sources = mutableMapOf<String, SourceState>()
        val sArr = p.getJSONArray("sources")
        for (i in 0 until sArr.length()) {
            val s = sArr.getJSONObject(i)
            sources[s.getString("id")] = SourceState(s.getString("id"), s.getLong("frames"), s.getInt("channels"), s.optString("origin"))
        }
        val tracks = mutableListOf<TrackState>()
        val tArr = p.getJSONArray("tracks")
        for (i in 0 until tArr.length()) {
            val t = tArr.getJSONObject(i)
            val cArr = t.getJSONArray("clips")
            val clips = (0 until cArr.length()).map { k ->
                val c = cArr.getJSONObject(k)
                ClipState(
                    c.getString("id"), c.getString("sourceId"), c.optString("name"), c.getLong("start"),
                    c.getLong("sourceOffset"), c.getLong("length"), c.optLong("fadeIn"), c.optLong("fadeOut"),
                    c.optDouble("gainDb", 0.0).toFloat(), c.getString("id") in missing,
                )
            }.sortedBy { it.start }
            val iArr = t.optJSONArray("inserts") ?: JSONArray()
            val inserts = (0 until iArr.length()).map { k ->
                val ins = iArr.getJSONObject(k)
                val params = mutableMapOf<String, Float>()
                runCatching { JSONObject(ins.optString("state", "{}")) }.getOrNull()?.let { st ->
                    for (key in st.keys()) st.optDouble(key, Double.NaN).takeIf { !it.isNaN() }?.let { params[key] = it.toFloat() }
                }
                InsertState(ins.getString("id"), ins.optString("type"), ins.optBoolean("bypass"), params)
            }
            tracks += TrackState(
                t.getString("id"), t.optString("name"), t.optDouble("volumeDb", 0.0).toFloat(),
                t.optDouble("pan", 0.0).toFloat(), t.optBoolean("mute"), t.optBoolean("solo"), t.optBoolean("armed"),
                t.optLong("color", 0xFF4FC3F7), clips, inserts,
            )
        }
        return ProjectState(
            p.getString("id"), p.optString("name"), o.optString("folder"), p.optDouble("bpm", 120.0),
            p.optInt("beatsPerBar", 4), p.optBoolean("metronome"), p.optDouble("masterDb", 0.0).toFloat(),
            p.optLong("recordLatencyOffset"), tracks, sources, o.optBoolean("dirty"), o.optBoolean("canUndo"),
            o.optBoolean("canRedo"), o.optBoolean("recording"), o.optLong("contentEnd"),
        )
    }
}

/** Utilidades de tiempo musical (puras, probadas en test/). */
object MusicTime {
    fun framesPerBeat(bpm: Double): Double = 60.0 * SAMPLE_RATE / bpm

    /** "compás.tiempo" empezando en 1.1 */
    fun barsBeats(frame: Long, bpm: Double, beatsPerBar: Int): String {
        val beat = (frame / framesPerBeat(bpm)).toLong()
        return "${beat / beatsPerBar + 1}.${beat % beatsPerBar + 1}"
    }

    fun clock(frame: Long): String {
        val totalMs = frame * 1000 / SAMPLE_RATE
        val m = totalMs / 60000
        val s = (totalMs / 1000) % 60
        val cs = (totalMs / 10) % 100
        return "%d:%02d.%02d".format(m, s, cs)
    }

    /** Ajusta a la rejilla de tiempos (beat) más cercana. */
    fun snapToBeat(frame: Long, bpm: Double): Long {
        val fpb = framesPerBeat(bpm)
        return (Math.round(frame / fpb) * fpb).toLong().coerceAtLeast(0)
    }

    fun msToFrames(ms: Double): Long = Math.round(ms * SAMPLE_RATE / 1000.0)
    fun framesToMs(f: Long): Double = f * 1000.0 / SAMPLE_RATE
}
