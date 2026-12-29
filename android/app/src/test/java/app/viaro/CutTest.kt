package app.viaro

import org.json.JSONObject
import org.junit.Assert.*
import org.junit.Assume.assumeTrue
import org.junit.Test
import java.io.File
import javax.xml.parsers.DocumentBuilderFactory
import kotlin.random.Random

/** Cutting roads: small made-up cases, and random stretches on real data (engine/build/osm/ *.json, answers of api/0.6/map.json). */
class CutTest {
    // One unit is about 11 m; the points of a line lie 110 m from each other.
    private fun way(id: Long, refs: List<Long>, vararg tags: Pair<String, String>, at: (Long) -> DoubleArray = { doubleArrayOf(47.0, 8.0 + it * .00145) }) = Thing("way", id, 3, mapOf("highway" to "residential", *tags), refs, refs.map(at))
    private fun spot(x: Double) = Spot(47.00002, 8.0 + x * .00145)
    private val slow = { w: Thing -> w.tags + ("maxspeed" to "30") }

    @Test fun middleOfOneRoad() { val w = way(1, listOf(0, 1, 2, 3, 4, 5, 6), "maxspeed" to "50"); val s = Cut.span(listOf(w), spot(1.5), spot(2.5))!!; assertEquals(110.0, s.metres, 2.0)
        val p = Cut.cut(s, slow); val l = p.pieces.getValue(1); assertEquals(3, l.size); assertEquals(2, p.points.size); assertEquals(listOf("50", "30", "50"), l.map { it.tags["maxspeed"] }); assertEquals(1L, l[2].id); assertTrue(l[0].id < 0 && l[1].id < 0) }
    @Test fun wholeRoadIsNotCut() { val w = way(1, listOf(0, 1, 2)); val p = Cut.cut(Cut.span(listOf(w), spot(0.05), spot(1.97))!!, slow); assertEquals(1, p.pieces.getValue(1).size); assertEquals(0, p.points.size) }
    @Test fun usesPointsThatAreThere() { val w = way(1, listOf(0, 1, 2, 3)); val p = Cut.cut(Cut.span(listOf(w), spot(1.02), spot(1.99))!!, slow); assertEquals(0, p.points.size); assertEquals(listOf(listOf(0L, 1L), listOf(1L, 2L), listOf(2L, 3L)), p.pieces.getValue(1).map { it.refs }) }
    @Test fun overSeveralRoads() { val l = listOf(way(1, listOf(0, 1, 2), "maxspeed" to "50"), way(2, listOf(4, 3, 2), "maxspeed" to "30"), way(3, listOf(4, 5, 6), "maxspeed" to "50")); val p = Cut.cut(Cut.span(l, spot(5.0), spot(1.0))!!, slow); assertEquals(setOf(1L, 3L), p.pieces.keys); assertEquals(listOf("50", "30"), p.pieces.getValue(1).map { it.tags["maxspeed"] }); assertEquals(listOf("30", "50"), p.pieces.getValue(3).map { it.tags["maxspeed"] }) }
    @Test fun noRoadBetween() { assertNull(Cut.span(listOf(way(1, listOf(0, 1)), way(2, listOf(3, 4))), spot(.5), spot(3.5))) }
    @Test fun roundaboutStaysWhole() { val ring = way(2, listOf(2, 7, 3, 8, 2)) { doubleArrayOf(47.0 + (if (it == 7L) .0002 else if (it == 8L) -.0002 else .0), 8.0 + (if (it > 6) 2.5 else it.toDouble()) * .00145) }
        val p = Cut.cut(Cut.span(listOf(way(1, listOf(0, 1, 2)), ring, way(3, listOf(3, 4, 5))), spot(1.0), spot(4.0))!!, slow); assertEquals(1, p.pieces.getValue(2).size); assertEquals(ring.refs, p.pieces.getValue(2)[0].refs); assertEquals(2, p.pieces.getValue(1).size) }
    @Test fun busGoesBothWays() { val w = way(1, listOf(1, 2, 3, 4)); val c = Cut.cut(Cut.span(listOf(w), spot(2.0), spot(3.0))!!, slow); val ids = c.pieces.getValue(1).map { it.id }
        val r = Relation(9, 1, mapOf("type" to "route"), listOf(Member("way", 5, ""), Member("way", 1, ""), Member("way", 6, ""), Member("way", 1, ""), Member("way", 5, ""))); val refs = mapOf(5L to listOf(0L, 1L), 6L to listOf(4L, 5L, 4L))
        assertEquals(setOf(5L, 6L), Cut.neighbours(c, listOf(r))); assertEquals(listOf(5L) + ids + 6L + ids.reversed() + 5L, Cut.relations(c, listOf(r), refs).relations[0].members.map { it.ref }) }
    @Test fun turnBanKeepsThePieceAtTheCrossing() { val w = way(1, listOf(1, 2, 3, 4)); val c = Cut.cut(Cut.span(listOf(w), spot(2.0), spot(3.0))!!, slow)
        fun ban(via: Long) = Relation(9, 1, mapOf("type" to "restriction"), listOf(Member("way", 1, "from"), Member("node", via, "via"), Member("way", 7, "to")))
        assertEquals(c.pieces.getValue(1).last().id, Cut.relations(c, listOf(ban(4)), emptyMap()).relations[0].members[0].ref); assertEquals(c.pieces.getValue(1).first().id, Cut.relations(c, listOf(ban(1)), emptyMap()).relations[0].members[0].ref)
        assertThrows(Cut.Tangled::class.java) { Cut.relations(c, listOf(ban(77)), emptyMap()) }; assertThrows(Cut.Tangled::class.java) { Cut.relations(c, listOf(Relation(9, 1, mapOf("type" to "enforcement"), listOf(Member("way", 1, "from")))), emptyMap()) } }

    @Test fun randomStretchesOnRealData() { val files = File("../../engine/build/osm").listFiles { f -> f.name.endsWith(".json") }.orEmpty(); assumeTrue(files.isNotEmpty())
        for (f in files) { val a = JSONObject(f.readText()).getJSONArray("elements"); val e = List(a.length()) { a.getJSONObject(it) }; fun tags(o: JSONObject) = o.optJSONObject("tags")?.let { t -> t.keys().asSequence().associateWith { t.getString(it) } }.orEmpty()
            val at = e.filter { it.getString("type") == "node" }.associate { it.getLong("id") to doubleArrayOf(it.getDouble("lat"), it.getDouble("lon")) }
            val ways = e.filter { it.getString("type") == "way" }.map { o -> val r = o.getJSONArray("nodes").let { n -> List(n.length()) { n.getLong(it) } }; Thing("way", o.getLong("id"), o.getLong("version"), tags(o), r, r.mapNotNull { at[it] }) }
            val refs = ways.associate { it.id to it.refs }
            val rels = e.filter { it.getString("type") == "relation" }.map { o -> val m = o.getJSONArray("members"); Relation(o.getLong("id"), o.getLong("version"), tags(o), List(m.length()) { m.getJSONObject(it).let { x -> Member(x.getString("type"), x.getLong("ref"), x.getString("role")) } }) }
            val roads = ways.filter { it.road && it.line.size == it.refs.size && it.tags["area"] != "yes" }; val rnd = Random(7); var none = 0; var tangled = 0; var cuts = 0; var changed = 0; var turns = 0; var forked = 0; var longest = 0.0; var slowest = 0L; val why = HashMap<String, Int>()
            repeat(1500) { val w = roads[rnd.nextInt(roads.size)]; val p = Cut.point(w, rnd.nextDouble() * (w.refs.size - 1)); val far = roads.filter { metresBetween(it.line[0][0], it.line[0][1], p[0], p[1]) < 500 }; val w2 = far.ifEmpty { listOf(w) }.let { it[rnd.nextInt(it.size)] }; val q = Cut.point(w2, rnd.nextDouble() * (w2.refs.size - 1))
                val t0 = System.nanoTime(); val s = Cut.span(ways, Spot(p[0], p[1]), Spot(q[0], q[1])); slowest = maxOf(slowest, System.nanoTime() - t0); if (s == null) { none++; return@repeat }; longest = maxOf(longest, s.metres)
                // The line has no holes and begins and ends where it was asked to.
                assertTrue(metresBetween(s.line.first()[0], s.line.first()[1], p[0], p[1]) < 30 && metresBetween(s.line.last()[0], s.line.last()[1], q[0], q[1]) < 30)
                assertEquals(s.metres, s.parts.filter { !it.way.closed }.sumOf { Cut.metres(it.way, it.from, it.to) }, 1.0 + s.parts.filter { it.way.closed }.sumOf { it.way.metres })
                val c = Cut.cut(s) { it.tags + ("maxspeed" to "30") }; val hit = rels.filter { r -> r.members.any { it.type == "way" && it.ref in c.pieces } }
                val need = Cut.neighbours(c, hit); val x = try { Cut.relations(c, hit, refs.filterKeys { it in need }) } catch (e: Cut.Tangled) { tangled++; why.merge(e.message!!, 1, Int::plus); return@repeat }
                val now = HashMap(refs); val fresh = x.points.associate { it.id to doubleArrayOf(it.lat, it.lon) }
                for ((id, l) in x.pieces) { val old = roads.first { it.id == id }; cuts += l.size - 1; assertEquals(1, l.count { it.id == id }); assertTrue(l.all { it.refs.size > 1 }); for (i in 1 until l.size) assertEquals(l[i - 1].refs.last(), l[i].refs.first())
                    val whole = l[0].refs + l.drop(1).flatMap { it.refs.drop(1) }; assertEquals(old.refs, whole.filter { it > 0 }); assertTrue(l.any { it.tags["maxspeed"] == "30" }); l.filter { it.tags["maxspeed"] != "30" || it.tags == old.tags }.forEach { assertEquals(old.tags, it.tags) }; l.forEach { now[it.id] = it.refs }
                    val g = whole.map { fresh[it] ?: at.getValue(it) }; assertEquals(old.metres, (1 until g.size).sumOf { metresBetween(g[it - 1][0], g[it - 1][1], g[it][0], g[it][1]) }, .5) }
                fun gaps(m: List<Member>, r: Map<Long, List<Long>>): Int { val l = m.filter { it.type == "way" && it.role !in setOf("platform", "platform_entry_only", "platform_exit_only", "stop") }; return (1 until l.size).count { i -> val a = r[l[i - 1].ref]; val b = r[l[i].ref]; a != null && b != null && setOf(a.first(), a.last()).none { it in b } && setOf(b.first(), b.last()).none { it in a } } }
                for (r in x.relations) { val old = rels.first { it.id == r.id }; changed++; assertEquals(old.members.filter { it.type != "way" || it.ref !in c.pieces }.map { it.ref to it.role }, r.members.filter { m -> m.type != "way" || c.pieces.values.none { l -> l.any { it.id == m.ref } } }.map { it.ref to it.role })
                    if (old.tags["type"] == "route") { // Where a line forks, both neighbours touch the same end: a gap there cannot be avoided.
                        val forks = old.members.indices.count { i -> val y = old.members[i]; val l = c.pieces[y.ref]; y.type == "way" && l != null && l.size > 1 && refs[y.ref]!!.let { o -> val b = refs[old.members.getOrNull(i - 1)?.ref].orEmpty(); val n = refs[old.members.getOrNull(i + 1)?.ref].orEmpty(); o.first() in b && o.first() in n || o.last() in b && o.last() in n } }
                        val more = gaps(r.members, now) - gaps(old.members, refs); forked += more.coerceAtLeast(0); assertTrue("route ${r.id}: $more gaps, $forks forks", more <= forks) }
                    if (old.tags["type"] == "restriction") { turns++; assertEquals(old.members.map { it.role }, r.members.map { it.role }); val via = r.members.first { it.role == "via" }; if (via.type == "node") for (m in r.members.filter { it.type == "way" }) now[m.ref]?.let { assertTrue(via.ref == it.first() || via.ref == it.last()) } } }
                val d = DocumentBuilderFactory.newInstance().newDocumentBuilder().parse(Cut.xml(x, 5).byteInputStream()); assertEquals(x.pieces.values.sumOf { it.size }, d.getElementsByTagName("way").length); assertEquals(x.relations.size, d.getElementsByTagName("relation").length) }
            println("${f.name}: no way $none, tangled $tangled $why, cuts $cuts, relations $changed, bans $turns, forks $forked, longest ${longest.toInt()} m, slowest ${slowest / 1_000_000} ms")
            assertTrue(cuts > 500 && turns > 20) } }
}
