package com.caucesound.app.data

/**
 * Ecualizador de tres bandas del motor (tipo "cs.eq3"). Los valores coinciden con core/src/Eq3.cpp; el motor
 * ajusta cualquier valor al paso permitido más cercano, así que la interfaz nunca puede dejarlo en un estado inválido.
 */
object Eq3 {
    const val TYPE = "cs.eq3"

    data class Band(val freqParam: String, val gainParam: String, val frequencies: List<Float>, val defaultFrequency: Float)

    val BANDS = listOf(
        Band("lowFreq", "lowGain", listOf(50f, 100f, 200f, 300f, 400f), 200f),
        Band("midFreq", "midGain", listOf(400f, 800f, 1500f, 3000f, 5000f), 1500f),
        Band("highFreq", "highGain", listOf(5000f, 7000f, 10000f, 12500f, 15000f), 10000f),
    )
    const val MIN_GAIN = -12f
    const val MAX_GAIN = 12f
    /** Pasos intermedios del deslizador (Compose): 13 valores de -12 a 12 dB = 11 intermedios. */
    const val GAIN_SLIDER_STEPS = 11
    const val BYPASS = "bypass"

    fun snapGain(db: Float): Float = (Math.round(db.coerceIn(MIN_GAIN, MAX_GAIN) / 2f) * 2f).let { if (it == 0f) 0f else it }

    fun formatFrequency(hz: Float): String = if (hz >= 1000f) {
        val k = hz / 1000f
        if (k == k.toInt().toFloat()) "${k.toInt()}k" else "%.1fk".format(java.util.Locale.ROOT, k)
    } else "${hz.toInt()}"
}
