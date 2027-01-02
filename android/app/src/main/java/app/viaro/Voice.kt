package app.viaro

import android.content.Context
import android.media.AudioAttributes
import android.media.AudioFocusRequest
import android.media.AudioManager
import android.media.MediaPlayer
import android.media.ToneGenerator
import android.os.Handler
import android.os.HandlerThread
import android.speech.tts.TextToSpeech
import android.speech.tts.UtteranceProgressListener
import android.util.Log
import java.util.Locale

/** Speaks instructions from recorded clips; the system voice only for names. Everything runs on its own thread. */
class Voice(private val c: Context, private val s: Settings) {
    private sealed interface Part { data class Clip(val name: String) : Part; data class Text(val text: String) : Part }
    private val handler = Handler(HandlerThread("voice").apply { start() }.looper)
    private val audio = c.getSystemService(AudioManager::class.java)
    private val attrs = AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_ASSISTANCE_NAVIGATION_GUIDANCE).setContentType(AudioAttributes.CONTENT_TYPE_SPEECH).build()
    private val focus = AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN_TRANSIENT_MAY_DUCK).setAudioAttributes(attrs).build()
    private val queue = ArrayDeque<Part>(); private var player: MediaPlayer? = null; private var busy = false; private var pack = "en"; private var round = 0
    private var tts: TextToSpeech? = null; private var ttsReady = false

    fun turn(trip: Trip, y: Say) {
        if (y.turn < 0) return say(listOf(Part.Clip("go_straight")), add = true)  // a new route: first the word about that, if there is one
        val m = trip.turns.getOrNull(y.turn) ?: return; val parts = ArrayList<Part>()
        val act = action(m, y.metres, y.way); if (act.isEmpty()) return
        if (y.metres > 0) parts += Part.Clip(Units.clip(y.metres))
        parts += act
        if (s.speakNames && y.metres > 0) name(m)?.let { parts += Part.Text(it) }
        trip.turns.getOrNull(y.then)?.let { n -> val a = action(n, 0).filterIsInstance<Part.Clip>(); if (a.isNotEmpty() && n.type != "arrive") { parts += Part.Clip("then"); parts += a } }
        say(parts)
    }
    /** "In 3 kilometres: traffic jam. The delay is about 10 minutes." */
    fun trouble(x: Trouble, ahead: Double) { val l = Words.spoken(c, s.voice.take(2)); val k = Words.trouble(l, x.kind); val km = ahead / (if (Units.miles) 1609.344 else 1000.0)
        val text = (if (ahead < 300) "" else if (km < 1) (if (Units.miles) l.getString(R.string.say_in_yards, (ahead / 91.44).toInt() * 100) else l.getString(R.string.say_in_m, (ahead / 100).toInt() * 100)) + " " else (if (Units.miles) l.resources.getQuantityString(R.plurals.say_in_miles, km.toInt(), km.toInt()) else l.getString(R.string.say_in_km, km.toInt())) + " ") + k + "." + if (x.lost >= 120 && x.stated) " " + l.getString(R.string.say_delay, x.lost / 60) else ""
        say(listOf(Part.Text(text))) }
    /** A double beep, then "Speed camera. 80." after an instruction that is being spoken. */
    fun camera(x: Cam) { beep(); val l = Words.spoken(c, s.voice.take(2)); say(listOf(Part.Text(l.getString(R.string.camera) + "." + if (x.limit > 0) " ${Units.limit(x.limit)}." else "")), add = true) }
    fun avoided(kinds: String) = say(listOf(Part.Text(Words.spoken(c, s.voice.take(2)).getString(if ("closure" in kinds) R.string.avoiding_closure else R.string.avoiding_jam))))
    /** "Get off at the next stop: Aarau." Spoken only into headphones: others are sitting around. */
    fun out(name: String) { val own = audio.getDevices(AudioManager.GET_DEVICES_OUTPUTS).any { it.type in OWN }; if (own) say(listOf(Part.Text(Words.spoken(c, s.voice.take(2)).getString(R.string.ride_out, name)))) }
    private val OWN = setOf(android.media.AudioDeviceInfo.TYPE_WIRED_HEADSET, android.media.AudioDeviceInfo.TYPE_WIRED_HEADPHONES, android.media.AudioDeviceInfo.TYPE_USB_HEADSET, android.media.AudioDeviceInfo.TYPE_BLUETOOTH_A2DP, android.media.AudioDeviceInfo.TYPE_BLE_HEADSET)
    fun rerouting() = say(listOf(Part.Clip("route_recalculating")))
    fun sample() = say(listOf(Part.Clip(Units.clip(300)), Part.Clip("make_a_right_turn")), true)

    private val clips = HashMap<String, Set<String>>()
    private fun action(m: Maneuver, metres: Int, way: String = m.way): List<Part> {
        if (way.isNotEmpty()) { val has = clips.getOrPut(s.voice) { (c.assets.list("voice/${s.voice}") ?: emptyArray()).toSet() }; val l = ArrayList<Part>()
            for (w in way.split('+').dropLast(1)) if ("way_$w.ogg" in has) { l += Part.Clip("way_$w"); if (w == "cross") l += Part.Clip("then") }
            val w = way.substringAfterLast('+'); l += if ("way_$w.ogg" in has) listOf(Part.Clip("way_$w")) else action(m, metres, ""); return l }
        val clip = when (m.type) {
            "left" -> "make_a_left_turn"; "right" -> "make_a_right_turn"; "sharp_left" -> "make_a_sharp_left_turn"; "sharp_right" -> "make_a_sharp_right_turn"
            "slight_left", "keep_left" -> "make_a_slight_left_turn"; "slight_right", "keep_right" -> "make_a_slight_right_turn"
            "exit_left", "exit_right" -> "exit"; "uturn" -> "make_a_u_turn"; "straight" -> "go_straight"
            "roundabout" -> return if (metres > 0) listOf(Part.Clip("enter_the_roundabout"), Part.Clip("take_the_${m.exit.coerceIn(1, 11)}_exit")) else listOf(Part.Clip("take_the_${m.exit.coerceIn(1, 11)}_exit"))
            "arrive" -> if (metres > 0) "destination" else "you_have_reached_the_destination"
            else -> return emptyList()
        }
        return listOf(Part.Clip(clip))
    }
    private fun name(m: Maneuver): String? {
        val to = when (s.voice.take(2)) { "de" -> "Richtung"; "es" -> "dirección"; else -> "towards" }
        val dir = m.sign?.to?.take(2)?.joinToString(", ")?.takeIf { it.isNotEmpty() }
        return listOfNotNull(m.junction.takeIf { it.isNotEmpty() && m.type.startsWith("exit") }, dir?.let { "$to $it" } ?: m.name.takeIf { it.isNotEmpty() && !m.type.startsWith("exit") }).joinToString(", ").takeIf { it.isNotEmpty() }
    }

    private fun say(p: List<Part>, always: Boolean = false, add: Boolean = false) { Log.i("viaro", "say " + p.joinToString(" ") { if (it is Part.Clip) it.name else "'" + (it as Part.Text).text + "'" }); if (always || s.voiceOn) { val id = s.voice; handler.post {
        pack = id; if (p.any { it is Part.Text }) startTts()
        if (!add) queue.clear(); queue.addAll(p)  // a newer sentence replaces what was not started yet
        if (!busy) { busy = true; audio.requestAudioFocus(focus); next() }
    } } }
    fun stop() = handler.post { round++; queue.clear(); player?.release(); player = null; tts?.stop(); end() }
    private fun end() { if (busy) { busy = false; audio.abandonAudioFocusRequest(focus) } }

    private fun next() {
        player?.release(); player = null
        val p = queue.removeFirstOrNull() ?: return end(); val mine = ++round
        val go = Runnable { if (mine == round) next() }
        try {
            when (p) {
                is Part.Clip -> { val m = MediaPlayer(); player = m
                    c.assets.openFd("voice/$pack/${p.name}.ogg").use { m.setDataSource(it.fileDescriptor, it.startOffset, it.length) }
                    m.setAudioAttributes(attrs); m.setOnCompletionListener { handler.post(go) }; m.setOnErrorListener { _, _, _ -> handler.post(go); true }
                    m.prepare(); m.start(); handler.postDelayed(go, m.duration + 3000L) }  // never wait for ever for a player
                is Part.Text -> { val t = tts; if (t == null || !ttsReady || t.setLanguage(Locale.forLanguageTag(pack.take(2))) < 0) { next(); return }
                    t.setAudioAttributes(attrs); t.setOnUtteranceProgressListener(object : UtteranceProgressListener() { override fun onStart(id: String?) {}; override fun onDone(id: String?) { handler.post(go) }; @Deprecated("old name") override fun onError(id: String?) { handler.post(go) } })
                    if (t.speak(p.text, TextToSpeech.QUEUE_FLUSH, null, "n$mine") != TextToSpeech.SUCCESS) next() else handler.postDelayed(go, 12_000) }
            }
        } catch (e: Exception) { Log.w("viaro", "voice: $p ${e.message}"); handler.post(go) }
    }
    private fun startTts() { if (tts == null) tts = TextToSpeech(c) { r -> handler.post { ttsReady = r == TextToSpeech.SUCCESS } } }

    /** One short double beep. */
    fun beep() { handler.post { try { val t = ToneGenerator(AudioManager.STREAM_MUSIC, 70); t.startTone(ToneGenerator.TONE_PROP_BEEP2, 250); handler.postDelayed({ t.release() }, 500) } catch (e: RuntimeException) { Log.w("viaro", "tone", e) } } }
}
