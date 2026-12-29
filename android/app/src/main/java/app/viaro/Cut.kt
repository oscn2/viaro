package app.viaro

import java.io.IOException
import java.util.PriorityQueue
import kotlin.math.ceil
import kotlin.math.cos
import kotlin.math.floor
import kotlin.math.hypot

data class Spot(val lat: Double, val lon: Double)
class Member(val type: String, val ref: Long, val role: String)
class Relation(val id: Long, val version: Long, val tags: Map<String, String>, val members: List<Member>)
/** A piece of a road. Places on a line are counted in points: 2.5 is half way between the third and the fourth. */
class Part(val way: Thing, val from: Double, val to: Double)
/** From one place to another along the roads. */
class Span(val parts: List<Part>, val line: List<DoubleArray>) { val metres = (1 until line.size).sumOf { metresBetween(line[it - 1][0], line[it - 1][1], line[it][0], line[it][1]) } }

/** Finds the stretch between two places and cuts roads there, together with the bus lines, turn bans and so on that use them. */
object Cut {
    /** A relation where Viaro cannot be sure which piece belongs into it: better a note than a damaged map. */
    class Tangled(m: String) : IOException(m)

    private fun usable(w: Thing) = w.road && w.refs.size > 1 && w.refs.size == w.line.size && w.tags["area"] != "yes"
    fun point(w: Thing, p: Double): DoubleArray { val i = floor(p).toInt().coerceIn(0, w.line.size - 1); val t = p - i; if (t <= 0.0 || i + 1 >= w.line.size) return w.line[i]; val a = w.line[i]; val b = w.line[i + 1]; return doubleArrayOf(a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t) }
    private fun leg(w: Thing, i: Int) = metresBetween(w.line[i][0], w.line[i][1], w.line[i + 1][0], w.line[i + 1][1])
    fun metres(w: Thing, from: Double, to: Double): Double { val a = minOf(from, to); val b = maxOf(from, to); var m = 0.0; for (i in floor(a).toInt() until ceil(b).toInt()) m += leg(w, i) * (minOf(b, i + 1.0) - maxOf(a, i.toDouble())); return m }

    private class Near(val way: Thing, val at: Double, val away: Double)
    private fun near(w: Thing, s: Spot, shared: Set<Pair<Long, Long>>): Near { val k = 111_320.0; val kx = k * cos(Math.toRadians(s.lat)); var best = 1e9; var at = 0.0
        for (i in 0 until w.line.size - 1) { val ax = (w.line[i][1] - s.lon) * kx; val ay = (w.line[i][0] - s.lat) * k; val dx = (w.line[i + 1][1] - s.lon) * kx - ax; val dy = (w.line[i + 1][0] - s.lat) * k - ay; val q = dx * dx + dy * dy
            val t = if (q == 0.0) 0.0 else (-(ax * dx + ay * dy) / q).coerceIn(0.0, 1.0); val m = hypot(ax + t * dx, ay + t * dy); if (m < best) { best = m; at = i + t } }
        // The points there are, when one is close enough: no new one, no tiny pieces.
        val n = w.line.size - 1.0; val i = floor(at).toInt().coerceAtMost(w.line.size - 2); val t = at - i; val l = leg(w, i)
        at = when { metres(w, 0.0, at) < 10 -> 0.0; metres(w, at, n) < 10 -> n; t * l < 4 -> i.toDouble(); (1 - t) * l < 4 -> i + 1.0; key(w.refs[i], w.refs[i + 1]) in shared -> if (t < .5) i.toDouble() else i + 1.0; else -> at }
        return Near(w, at, best) }
    /** The place on the nearest road, or null when there is none close by. */
    fun snap(all: List<Thing>, s: Spot): Spot? = all.filter(::usable).map { near(it, s, emptySet()) }.filter { it.away < 40 }.minByOrNull { it.away }?.let { val p = point(it.way, it.at); Spot(p[0], p[1]) }
    private fun key(a: Long, b: Long) = if (a < b) a to b else b to a

    private class Edge(val to: Long, val way: Thing, val i: Int, val j: Int)
    private class Step(val way: Thing, val from: Double, val to: Double)

    /** The stretch between two places, or null when no road joins them in what was loaded. Stays on the road of the ends where it can. */
    fun span(all: List<Thing>, a: Spot, b: Spot): Span? {
        val ways = all.filter(::usable); val seen = HashSet<Pair<Long, Long>>(); val shared = HashSet<Pair<Long, Long>>()
        for (w in all) for (i in 1 until w.refs.size) key(w.refs[i - 1], w.refs[i]).let { if (!seen.add(it)) shared.add(it) }
        fun ends(s: Spot): List<Near> { val l = ways.map { near(it, s, shared) }.filter { it.away < 40 }.sortedBy { it.away }; return l.filter { it.away < l[0].away + 15 }.take(4) }
        val from = ends(a); val to = ends(b); if (from.isEmpty() || to.isEmpty()) return null
        val next = HashMap<Long, ArrayList<Edge>>()
        for (w in ways) for (i in 1 until w.refs.size) { next.getOrPut(w.refs[i - 1]) { ArrayList(4) } += Edge(w.refs[i], w, i - 1, i); next.getOrPut(w.refs[i]) { ArrayList(4) } += Edge(w.refs[i - 1], w, i, i - 1) }
        var best = Double.MAX_VALUE; var steps = emptyList<Step>()
        for (s in from) {
            val names = setOfNotNull(s.way.tags["name"], s.way.tags["ref"])
            fun price(w: Thing) = if (w.id == s.way.id || w.tags["name"] in names || w.tags["ref"] in names) 1.0 else if (w.tags["highway"] in setOf("service", "track", "pedestrian")) 3.0 else 1.5
            val cost = HashMap<Long, Double>(); val back = HashMap<Long, Pair<Long, Edge>>(); val first = HashMap<Long, Double>(); val q = PriorityQueue<Pair<Double, Long>>(compareBy { it.first }); val done = HashSet<Long>()
            for (p in setOf(floor(s.at).toInt(), ceil(s.at).toInt())) { val m = metres(s.way, s.at, p.toDouble()); val n = s.way.refs[p]; if (m < (cost[n] ?: 1e18)) { cost[n] = m; first[n] = p.toDouble(); q.add(m to n) } }
            while (q.isNotEmpty()) { val (c, n) = q.poll()!!; if (!done.add(n) || c > 15_000) continue
                for (e in next[n].orEmpty()) { val x = c + leg(e.way, minOf(e.i, e.j)) * price(e.way); if (x < (cost[e.to] ?: 1e18)) { cost[e.to] = x; back[e.to] = n to e; first.remove(e.to); q.add(x to e.to) } } }
            for (t in to) { val more = 4 * (s.away + t.away)
                if (s.way.id == t.way.id && !s.way.closed) { val c = metres(s.way, s.at, t.at) + more; if (c < best) { best = c; steps = listOf(Step(s.way, s.at, t.at)) } }
                for (p in setOf(floor(t.at).toInt(), ceil(t.at).toInt())) { var n = t.way.refs[p]; val c = (cost[n] ?: continue) + metres(t.way, p.toDouble(), t.at) * price(t.way) + more; if (c >= best) continue
                    val l = ArrayList<Step>(); if (p.toDouble() != t.at) l += Step(t.way, p.toDouble(), t.at)
                    while (true) { val (o, e) = back[n] ?: break; l += Step(e.way, e.i.toDouble(), e.j.toDouble()); n = o }
                    first.getValue(n).let { if (it != s.at) l += Step(s.way, s.at, it) }; best = c; steps = l.asReversed() } } }
        // One step for each road.
        val joined = ArrayList<Step>(); for (x in steps) { val o = joined.lastOrNull(); if (o != null && o.way.id == x.way.id && (o.to == x.from || x.way.closed)) joined[joined.size - 1] = Step(x.way, o.from, x.to) else joined += x }
        val l = joined.filter { it.from != it.to || it.way.closed }; if (l.isEmpty() || l.map { it.way.id }.distinct().size < l.size) return null
        val line = ArrayList<DoubleArray>(); for (x in steps) { line += point(x.way, x.from); if (x.from <= x.to) for (i in floor(x.from).toInt() + 1 until ceil(x.to).toInt()) line += x.way.line[i] else for (i in ceil(x.from).toInt() - 1 downTo floor(x.to).toInt() + 1) line += x.way.line[i]; line += point(x.way, x.to) }
        // A roundabout is never cut.
        return Span(l.map { if (it.way.closed) Part(it.way, 0.0, it.way.refs.size - 1.0) else Part(it.way, minOf(it.from, it.to), maxOf(it.from, it.to)) }, line)
    }

    class Piece(val id: Long, val refs: List<Long>, val tags: Map<String, String>)
    class Point(val id: Long, val lat: Double, val lon: Double)
    /** What is to be sent. [pieces]: for every road that is cut, its pieces from its first point to its last; the longest keeps the number of the road. */
    class Plan(val points: List<Point>, val pieces: Map<Long, List<Piece>>, val versions: Map<Long, Long>, val relations: List<Relation>)

    /** The roads to be cut or changed. [tags]: the new tags of a road inside the stretch. */
    fun cut(s: Span, tags: (Thing) -> Map<String, String>): Plan { val points = ArrayList<Point>(); val pieces = LinkedHashMap<Long, List<Piece>>(); val versions = HashMap<Long, Long>(); var id = 0L
        for (p in s.parts) { val w = p.way; val new = tags(w); if (new == w.tags) continue; val n = w.refs.size - 1.0; versions[w.id] = w.version
            val at = listOf(0.0, p.from, p.to, n).distinct()
            val ends = at.associateWith { x -> if (x == floor(x)) w.refs[x.toInt()] else { val c = point(w, x); points += Point(--id, c[0], c[1]); id } }
            val parts = at.zipWithNext { a, b -> Triple(a, b, listOf(ends.getValue(a)) + (floor(a).toInt() + 1 until ceil(b).toInt()).map { w.refs[it] } + ends.getValue(b)) }
            val keep = parts.maxBy { metres(w, it.first, it.second) }
            pieces[w.id] = parts.map { x -> Piece(if (x === keep) w.id else --id, x.third, if (x.first >= p.from && x.second <= p.to) new else w.tags) } }
        return Plan(points, pieces, versions, emptyList()) }

    /** Roads whose points must be known to put the pieces into [l] in the right order. */
    fun neighbours(p: Plan, l: List<Relation>): Set<Long> { val cut = p.pieces.filter { it.value.size > 1 }.keys; val o = HashSet<Long>()
        for (r in l) { val m = r.members; m.forEachIndexed { i, x -> if (x.type == "way" && x.ref in cut) { m.getOrNull(i - 1)?.let { if (it.type == "way") o += it.ref }; m.getOrNull(i + 1)?.let { if (it.type == "way") o += it.ref }; if (turn(r)) m.forEach { if (it.type == "way" && it.role in VIA) o += it.ref } } } }
        return o - cut }
    private val VIA = setOf("via", "intersection")
    private fun turn(r: Relation) = r.tags["type"].orEmpty().let { it.startsWith("restriction") || it == "connectivity" || it == "destination_sign" }
    private val LISTS = setOf("route", "superroute", "multipolygon", "boundary", "street", "associatedStreet", "network", "site", "collection", "bridge", "tunnel")

    /** The relations with the pieces in place of the roads that were cut. [refs]: points of the roads from [neighbours]. */
    fun relations(p: Plan, l: List<Relation>, refs: Map<Long, List<Long>>): Plan { val cut = p.pieces.filter { it.value.size > 1 }
        fun of(m: Member?): List<Long> = if (m == null || m.type != "way") emptyList() else cut[m.ref]?.let { x -> listOf(x.first().refs.first(), x.last().refs.last()) } ?: refs[m.ref].orEmpty()
        val out = ArrayList<Relation>()
        for (r in l.distinctBy { it.id }) { val m = r.members; if (m.none { it.type == "way" && it.ref in cut }) continue
            val kind = r.tags["type"].orEmpty(); if (!turn(r) && kind !in LISTS) throw Tangled("relation ${r.id} $kind")
            val new = ArrayList<Member>(m.size + 4)
            m.forEachIndexed { i, x -> val c = if (x.type == "way") cut[x.ref] else null
                if (c == null) new += x
                else if (turn(r) && x.role !in VIA) { // Only the piece that touches the crossing.
                    val via = m.filter { it.role in VIA }.flatMap { if (it.type == "node") listOf(it.ref) else of(it) }.toSet()
                    val t = c.filter { it.refs.first() in via || it.refs.last() in via }; if (t.size != 1) throw Tangled("relation ${r.id} ${x.role}"); new += Member("way", t[0].id, x.role) }
                else { val a = c.first().refs.first(); val b = c.last().refs.last(); val before = of(m.getOrNull(i - 1)); val after = of(m.getOrNull(i + 1))
                    val ahead = (if (a in before) 1 else 0) + (if (b in after) 1 else 0); val behind = (if (b in before) 1 else 0) + (if (a in after) 1 else 0)
                    (if (behind > ahead || behind == ahead && x.role == "backward") c.asReversed() else c).forEach { new += Member("way", it.id, x.role) } } }
            out += Relation(r.id, r.version, r.tags, new) }
        return Plan(p.points, p.pieces, p.versions, out) }

    /** One upload: the server takes all of it or nothing. */
    fun xml(p: Plan, set: Long): String { fun e(s: String) = Edits.esc(s)
        fun way(x: Piece, v: String) = "<way id=\"${x.id}\"$v changeset=\"$set\">" + x.refs.joinToString("") { "<nd ref=\"$it\"/>" } + Edits.xml(x.tags) + "</way>"
        val all = p.pieces.values.flatten()
        val new = p.points.joinToString("") { "<node id=\"${it.id}\" changeset=\"$set\" lat=\"${Edits.deg(it.lat)}\" lon=\"${Edits.deg(it.lon)}\"/>" } + all.filter { it.id < 0 }.joinToString("") { way(it, "") }
        return "<osmChange version=\"0.6\" generator=\"Viaro\">" + (if (new.isEmpty()) "" else "<create>$new</create>") + "<modify>" + all.filter { it.id > 0 }.joinToString("") { way(it, " version=\"${p.versions.getValue(it.id)}\"") } +
            p.relations.joinToString("") { r -> "<relation id=\"${r.id}\" version=\"${r.version}\" changeset=\"$set\">" + r.members.joinToString("") { "<member type=\"${e(it.type)}\" ref=\"${it.ref}\" role=\"${e(it.role)}\"/>" } + Edits.xml(r.tags) + "</relation>" } + "</modify></osmChange>" }
}
