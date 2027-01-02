package app.viaro

import java.util.Locale

/** Addresses from other apps, above all the address book: several lines, with postcode, canton and country in any order. */
object Addresses {
    /** What a link asks for: a position, or a [text] to look for. */
    data class Link(val lat: Double?, val lon: Double?, val name: String, val text: String)
    private val point = Regex("""^\s*(?:loc:)?\s*(-?\d{1,2}(?:\.\d+)?)\s*,\s*(-?\d{1,3}(?:\.\d+)?)(?:\s*,\s*-?\d+(?:\.\d+)?)?\s*(?:\((.*)\))?\s*$""", RegexOption.DOT_MATCHES_ALL)
    private val label = Regex("""^(.*?)\s*\(([^()]*)\)\s*$""", RegexOption.DOT_MATCHES_ALL)

    /** geo:47.1,8.5?q=47.1,8.5(Name), geo:0,0?q=Street 1, Town and google.navigation:q=... */
    fun link(uri: String): Link? {
        val rest = uri.substringAfter(':', "").trimStart('/', '?'); if (rest.isEmpty()) return null
        val base = if (uri.startsWith("geo:")) at(rest.substringBefore('?').substringBefore(';')) else null
        val q = (if (uri.startsWith("geo:")) rest.substringAfter('?', "") else rest).split('&').firstOrNull { it.startsWith("q=") }?.let { decode(it.substring(2)).trim() }.orEmpty()
        at(q)?.let { return it.copy(name = it.name.ifEmpty { base?.name.orEmpty() }) }
        // The position of the link is better than anything found by its text.
        val (text, name) = label.find(q)?.let { it.groupValues[1].trim() to it.groupValues[2].trim() } ?: (q to "")
        if (base != null) return base.copy(name = name.ifEmpty { oneLine(text) }.ifEmpty { base.name })
        return if (text.isEmpty()) name.takeIf { it.isNotEmpty() }?.let { Link(null, null, "", it) } else Link(null, null, name, text)
    }
    private fun at(s: String): Link? { val m = point.find(s) ?: return null; val a = m.groupValues[1].toDouble(); val b = m.groupValues[2].toDouble()
        return if ((a == 0.0 && b == 0.0) || a !in -85.0..85.0 || b !in -180.0..180.0) null else Link(a, b, m.groupValues[3].trim(), "") }
    /** Some apps write spaces as "+"; in a plus code it is a real plus. */
    private fun decode(s: String): String { val t = if (Regex("(?i)(^|[^a-z0-9])[23456789cfghjmpqrvwx]{4,8}\\+[23456789cfghjmpqrvwx]{2,3}($|[^a-z0-9])").containsMatchIn(s)) s.replace("+", "%2B") else s
        return try { java.net.URLDecoder.decode(t, "UTF-8") } catch (_: IllegalArgumentException) { s.replace('+', ' ') } }
    /** A place without an address is kept in the address book by its position, in the first line: "47.123450, 8.123450". */
    fun spot(text: String): Pair<Double, Double>? = text.trim().substringBefore('\n').takeIf { precise.matches(it.trim()) }?.let { at(it) }?.let { it.lat!! to it.lon!! }
    private val precise = Regex("""-?\d{1,2}\.\d{4,},\s*-?\d{1,3}\.\d{4,}""")
    fun oneLine(s: String) = s.split('\n', '\r').map { it.trim().trim(',') }.filter { it.isNotEmpty() }.joinToString(", ")

    // ---- where it is ----
    private val lands: Set<String> by lazy { val l = listOf("en", "de", "fr", "it", "es", "pt").map { Locale.forLanguageTag(it) } + Locale.getDefault()
        Locale.getISOCountries().flatMap { c -> val x = Locale.Builder().setRegion(c).build(); l.map { fold(x.getDisplayCountry(it)) } + fold(c) }.toSet() + setOf("usa", "uk", "england", "scotland", "wales") }
    /** Small letters without accents; "Zuerich" and "Zürich" are the same. */
    fun fold(s: String) = java.text.Normalizer.normalize(s.lowercase(Locale.ROOT).replace("ß", "ss"), java.text.Normalizer.Form.NFD).replace(Regex("\\p{M}+"), "").replace(Regex("[^\\p{L}\\p{N}]+"), " ").replace("ae", "a").replace("oe", "o").replace("ue", "u").trim()
    private fun words(s: String) = fold(s).split(' ').filter { it.isNotEmpty() }
    private fun digits(s: String) = s.any { it.isDigit() }
    private val towns = setOf("city", "town", "village", "suburb", "hamlet", "postcode")

    /** Lines and parts between commas, without the country. */
    fun parts(text: String): List<String> = text.split('\n', '\r', ',', ';').map { it.trim() }.filter { it.isNotEmpty() }.let { l -> l.filterIndexed { i, p -> i == 0 || fold(p) !in lands }.ifEmpty { l } }

    /** The place of an address, or null when nothing on the maps is surely meant. [find] asks the maps. */
    fun locate(text: String, find: (String) -> List<Place>): Place? {
        val p = parts(text).take(7); if (p.isEmpty()) return null; val all = words(p.joinToString(" "))
        val cities = p.drop(1).ifEmpty { p }; val streets = p.filter { x -> digits(x) && x.any { it.isLetter() } }
        val asks = LinkedHashSet<String>(); asks += p.joinToString(", ")
        for (s in streets) for (c in cities) if (c != s) { asks += "$s, $c"; val name = c.split(' ').filter { !digits(it) }.joinToString(" "); if (name != c && name.length > 2) asks += "$s, $name" }
        val around by lazy { cities.asSequence().map { c -> c.split(' ').filter { !digits(it) }.joinToString(" ") }.filter { it.length > 2 }.distinct().take(3).flatMap { c -> find(c).filter { it.cls in towns && fold(it.name) == fold(c) }.take(3) }.toList() }
        for (q in asks.take(10)) find(q).take(6).firstOrNull { h -> h.cls !in towns && named(h, all) && (inTown(h, all) || around.any { it.near(h) < 12_000 }) }?.let { return it }
        // Only a town, or a name without a number: "8610 Uster", "Schloss Rapperswil".
        if (streets.isEmpty() || p.size == 1) find(p.joinToString(" ")).firstOrNull()?.let { h -> if (words(h.name).let { w -> w.isNotEmpty() && w.all { it in all } } && (h.cls in towns || inTown(h, all) || p.size == 1)) return h }
        return null
    }
    /** Is the town of the answer one that was written? */
    private fun inTown(h: Place, all: List<String>): Boolean = h.city.split(", ").any { c -> var w = words(c); while (w.size > 1 && w.last().length < 3) w = w.dropLast(1); w.isNotEmpty() && w.joinToString(" ").length > 1 && " ${all.joinToString(" ")} ".contains(" ${w.joinToString(" ")} ") }
    /** Street and number of the answer are those that were written, short forms allowed. */
    private fun named(h: Place, all: List<String>): Boolean {
        val w = words(h.name); val nr = w.filter { digits(it) }; val names = w.filter { !digits(it) && it.length > 3 }
        val hit = names.any { n -> all.any { a -> a == n || a.length > 3 && n.startsWith(a.take(maxOf(4, minOf(a.length, n.length) - 3))) } }
        // "Carrera 15 # 93-20" is written "Cra 15 # 93-20": there the numbers say which street it is.
        return if (nr.size > 1) nr.all { it in all } else (hit || names.isEmpty()) && nr.all { n -> n in all || all.any { it.length > n.length && it.startsWith(n) && it[n.length].isLetter() } }
    }
}
