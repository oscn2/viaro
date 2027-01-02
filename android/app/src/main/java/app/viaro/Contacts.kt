package app.viaro

import android.Manifest
import android.content.ContentProviderOperation
import android.content.ContentResolver
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.provider.ContactsContract
import android.provider.ContactsContract.CommonDataKinds.Phone
import android.provider.ContactsContract.CommonDataKinds.StructuredName
import android.provider.ContactsContract.CommonDataKinds.StructuredPostal
import android.provider.ContactsContract.Data
import android.provider.ContactsContract.RawContacts
import android.util.Log
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.input.KeyboardCapitalization
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/** Reads and changes one person of the address book. Only what was changed is written; everything else of the contact stays. */
object Contacts {
    /** An address (parts as in [HOME]) or a number (one part). The same entry of several accounts is one line with several [rows]; none: new. */
    data class Line(val rows: List<Long>, val type: Int, val label: String, val old: List<String>, val now: List<String> = old) { val gone get() = now.all { it.isBlank() }; val changed get() = now.map { it.trim() } != old
        /** The whole address was written into one field, as many apps do. */ val block get() = old[0].any { it == '\n' || it == ',' } && old.drop(1).all { it.isEmpty() } }
    /** [versions]: of the entries behind it, to notice when something else changed them meanwhile. [target]: where new lines go; null when nothing can be written. */
    data class Card(val name: String, val nameRows: List<Long>, val homes: List<Line>, val phones: List<Line>, /** label and number */ val calls: List<Pair<String, String>>, val versions: Map<Long, Int>, val target: Long?)
    val HOME = listOf(StructuredPostal.STREET, StructuredPostal.NEIGHBORHOOD, StructuredPostal.POSTCODE, StructuredPostal.CITY, StructuredPostal.REGION, StructuredPostal.COUNTRY)

    /** The person to whom this entry belongs, or null when it is gone. Not for the main thread. */
    fun card(c: Context, row: Long): Card? = c.contentResolver.query(Data.CONTENT_URI, arrayOf(Data.CONTACT_ID), "${Data._ID}=?", arrayOf("$row"), null)?.use { if (it.moveToFirst()) it.getLong(0) else null }?.let { card(c, it, row) }
    /** The contact that was chosen in the address book. */
    fun picked(c: Context, u: Uri): Card? = c.contentResolver.query(u, arrayOf(ContactsContract.Contacts._ID), null, null, null)?.use { if (it.moveToFirst()) it.getLong(0) else null }?.let { card(c, it, 0) }
    private fun card(c: Context, id: Long, row: Long): Card? { val r = c.contentResolver
        fun <T> ask(u: Uri, what: Array<String>, where: String, a: Long, f: (android.database.Cursor) -> T): List<T> = r.query(u, what, where, arrayOf("$a"), null)?.use { x -> List(x.count) { x.moveToNext(); f(x) } }.orEmpty()
        val main = ask(ContactsContract.Contacts.CONTENT_URI, arrayOf(ContactsContract.Contacts.DISPLAY_NAME, "name_raw_contact_id"), "_id=?", id) { (it.getString(0) ?: "") to it.getLong(1) }.firstOrNull() ?: return null
        // Some accounts, like those of messengers, only show their own copy and take no changes.
        val shut = ContentResolver.getSyncAdapterTypes().filter { it.authority == ContactsContract.AUTHORITY && !it.supportsUploading() }.map { it.accountType }.toSet()
        val versions = ask(RawContacts.CONTENT_URI, arrayOf(RawContacts._ID, RawContacts.VERSION, RawContacts.ACCOUNT_TYPE), "${RawContacts.CONTACT_ID}=? AND ${RawContacts.DELETED}=0", id) { if (it.getString(2) in shut) null else it.getLong(0) to it.getInt(1) }.filterNotNull().toMap()
        val names = ArrayList<Long>(); val homes = ArrayList<Pair<Long, Line>>(); val phones = ArrayList<Pair<Long, Line>>(); val calls = ArrayList<Pair<String, String>>()
        r.query(Data.CONTENT_URI, null, "${Data.CONTACT_ID}=?", arrayOf("$id"), "${Data.IS_SUPER_PRIMARY} DESC, ${Data._ID}")?.use { x ->
            fun s(k: String) = x.getString(x.getColumnIndexOrThrow(k))?.trim().orEmpty()
            fun n(k: String) = x.getLong(x.getColumnIndexOrThrow(k))
            while (x.moveToNext()) { val raw = n(Data.RAW_CONTACT_ID); val own = raw in versions; val me = n(Data._ID)
                when (s(Data.MIMETYPE)) {
                    StructuredName.CONTENT_ITEM_TYPE -> if (own && s(StructuredName.DISPLAY_NAME) == main.first.trim()) names += me
                    StructuredPostal.CONTENT_ITEM_TYPE -> if (own) { val t = n(StructuredPostal.TYPE).toInt(); val v = HOME.map { s(it) }; homes += raw to Line(listOf(me), t, StructuredPostal.getTypeLabel(c.resources, if (t == 0 && s(StructuredPostal.LABEL).isEmpty()) StructuredPostal.TYPE_OTHER else t, s(StructuredPostal.LABEL)).toString(), if (v.all { it.isEmpty() }) listOf(s(StructuredPostal.FORMATTED_ADDRESS)) + v.drop(1) else v) }
                    Phone.CONTENT_ITEM_TYPE -> { val t = n(Phone.TYPE).toInt(); val l = Phone.getTypeLabel(c.resources, t, s(Phone.LABEL)).toString(); val nr = s(Phone.NUMBER); if (nr.isNotEmpty()) { calls += l to nr; if (own) phones += raw to Line(listOf(me), t, l, listOf(nr)) } } } } }
        fun once(l: List<Pair<Long, Line>>) = l.map { it.second }.groupBy { x -> x.old.map { Addresses.fold(it) } }.values.map { g -> g[0].copy(rows = g.flatMap { it.rows }) }
        return Card(main.first, names, once(homes), phones.map { it.second }.groupBy { plain(it.old[0]) }.values.map { g -> g[0].copy(rows = g.flatMap { it.rows }) }, calls.distinctBy { plain(it.second) }, versions, homes.firstOrNull { it.second.rows[0] == row }?.first ?: main.second.takeIf { it in versions } ?: versions.keys.firstOrNull()) }
    private fun plain(nr: String) = nr.filter { it.isDigit() || it == '+' || it == '*' || it == '#' }

    /** Writes the changes, all or nothing. False when the contact was changed elsewhere since it was read. Not for the main thread. */
    fun save(c: Context, card: Card, name: String, homes: List<Line>, phones: List<Line>): Boolean {
        val ops = ArrayList<ContentProviderOperation>(); val n = name.trim()
        for ((raw, v) in card.versions) ops += ContentProviderOperation.newAssertQuery(RawContacts.CONTENT_URI).withSelection("${RawContacts._ID}=? AND ${RawContacts.VERSION}=? AND ${RawContacts.DELETED}=0", arrayOf("$raw", "$v")).withExpectedCount(1).build()
        val before = ops.size
        fun row(id: Long) = "${Data._ID}=?" to arrayOf("$id")
        if (n.isNotEmpty() && n != card.name.trim()) for (i in card.nameRows) ops += row(i).let { (w, a) -> ContentProviderOperation.newUpdate(Data.CONTENT_URI).withSelection(w, a).withValue(StructuredName.DISPLAY_NAME, n).build() }
        fun lines(l: List<Line>, mime: String, keys: List<String>, typeKey: String) { for (x in l.filter { it.changed }) { val v = x.now.map { it.trim() }
            if (x.rows.isEmpty()) { if (!x.gone && card.target != null) ops += ContentProviderOperation.newInsert(Data.CONTENT_URI).withValue(Data.RAW_CONTACT_ID, card.target).withValue(Data.MIMETYPE, mime).withValue(typeKey, x.type).also { o -> keys.forEachIndexed { i, k -> if (v[i].isNotEmpty()) o.withValue(k, v[i]) } }.build() }
            else for (i in x.rows) { val (w, a) = row(i); ops += if (x.gone) ContentProviderOperation.newDelete(Data.CONTENT_URI).withSelection(w, a).build() else ContentProviderOperation.newUpdate(Data.CONTENT_URI).withSelection(w, a).also { o -> keys.forEachIndexed { k, key -> o.withValue(key, v[k].ifEmpty { null }) } }.build() } } }
        lines(homes, StructuredPostal.CONTENT_ITEM_TYPE, HOME, StructuredPostal.TYPE); lines(phones, Phone.CONTENT_ITEM_TYPE, listOf(Phone.NUMBER), Phone.TYPE)
        if (ops.size == before) return true
        return try { c.contentResolver.applyBatch(ContactsContract.AUTHORITY, ops); true } catch (e: android.content.OperationApplicationException) { Log.w("viaro", "contact: changed meanwhile"); false } }
    /** The address as one text, the way it is looked for on the maps. */
    fun text(l: Line) = l.now.let { v -> listOf(v[0], v[1], "${v[2]} ${v[3]}", v[4], v[5]).map { it.trim() }.filter { it.isNotEmpty() }.joinToString("\n") }
}

/** Calling and changing the people who live at this place. */
@Composable fun PeopleHere(app: ViaroApp, p: Place) { val all by app.layers.people.collectAsStateWithLifecycle(); val here = remember(all, p) { all.filter { metresBetween(it.lat, it.lon, p.lat, p.lon) < 2 }.distinctBy { it.row } }
    if (here.isNotEmpty()) Column(Modifier.heightIn(max = 190.dp).verticalScroll(rememberScrollState())) { for (x in here) key(x.row) { PersonRow(app, p, x, here.size > 1) } } }

@OptIn(ExperimentalLayoutApi::class) @Composable private fun PersonRow(app: ViaroApp, p: Place, x: Person, named: Boolean) { val c = LocalContext.current; val scope = rememberCoroutineScope(); var turn by remember { mutableIntStateOf(0) }; var editing by remember { mutableStateOf<Contacts.Card?>(null) }; var calling by remember { mutableStateOf(false) }
    val card by produceState<Contacts.Card?>(null, x, turn) { value = withContext(Dispatchers.IO) { try { Contacts.card(c, x.row) } catch (e: RuntimeException) { Log.w("viaro", "contact: ${e.javaClass.simpleName}"); null } } }; val k = card ?: return
    fun dial(nr: String) { calling = false; try { c.startActivity(Intent(Intent.ACTION_DIAL, Uri.fromParts("tel", nr, null))) } catch (_: Exception) {} }
    if (named) Text(k.name, Modifier.padding(top = 4.dp), style = MaterialTheme.typography.titleSmall, maxLines = 1, overflow = TextOverflow.Ellipsis)
    FlowRow { if (k.calls.isNotEmpty()) TextButton({ if (k.calls.size == 1) dial(k.calls[0].second) else calling = true }) { SignText("phone", stringResource(R.string.call)) }
        if (k.target != null) TextButton({ editing = k }) { SignText("pencil", stringResource(R.string.contact_edit)) } }
    if (calling) AlertDialog({ calling = false }, title = { Text(k.name) }, confirmButton = { TextButton({ calling = false }) { Text(stringResource(R.string.cancel)) } }, text = { Column(Modifier.verticalScroll(rememberScrollState())) { for ((l, nr) in k.calls) Column(Modifier.fillMaxWidth().clickable { dial(nr) }.padding(vertical = 10.dp)) { Text(nr, style = MaterialTheme.typography.titleMedium); Text(l, style = MaterialTheme.typography.bodySmall) } } })
    editing?.let { e -> ContactEditor(e, x.row, { editing = null; turn++ }) { name, homes -> editing = null; turn++
        scope.launch { val s = app.session; val mine = homes.firstOrNull { x.row in it.rows }; val title = if (named) p.name.replace(x.name, name) else name
            val new = homes.firstOrNull { it.changed && !it.gone }; val next = new ?: homes.firstOrNull { !it.gone }; val moved = new != null || mine == null || mine.gone  // straight to what was just written
            val at = if (!moved) p.copy(name = title) else next?.let { l -> withContext(Dispatchers.Default) { app.layers.locate(Contacts.text(l)) }?.let { Place(name, it.lat, it.lon, Addresses.oneLine(Contacts.text(l)), "contact", about = it.about) } }
            app.layers.refresh(); if (s.mode.value.let { it is Mode.Show && it.place == p }) { if (at != null) s.show(at) else { s.browse(); if (next != null) s.message.value = R.string.contact_off_map } } } } }
}

/** Puts the address of this place into a contact. */
@Composable fun ToContact(app: ViaroApp, p: Place) { val c = LocalContext.current; val scope = rememberCoroutineScope(); var open by remember(p) { mutableStateOf<Pair<Contacts.Card, List<String>>?>(null) }
    val pick = rememberLauncherForActivityResult(ActivityResultContracts.PickContact()) { u -> if (u != null) scope.launch { val x = withContext(Dispatchers.IO) { try { Contacts.picked(c, u)?.to(app.layers.write(p)) } catch (e: Exception) { Log.w("viaro", "contact: ${e.javaClass.simpleName}"); null } }; if (x?.first?.target == null) app.session.message.value = R.string.contact_locked else open = x } }
    TextButton({ try { pick.launch(null) } catch (_: android.content.ActivityNotFoundException) { app.session.message.value = R.string.contact_locked } }) { SignText("person", stringResource(R.string.contact_attach)) }
    open?.let { (k, a) -> ContactEditor(k, 0, { open = null }, a) { name, homes -> open = null; val new = homes.firstOrNull { it.changed && !it.gone }; val s = app.session; s.message.value = R.string.contact_saved
        scope.launch { val at = new?.let { l -> withContext(Dispatchers.Default) { app.layers.locate(Contacts.text(l)) }?.let { Place(name, it.lat, it.lon, Addresses.oneLine(Contacts.text(l)), "contact", about = it.about) } }; app.layers.refresh(); if (at != null && s.mode.value.let { it is Mode.Show && it.place == p }) s.show(at) } } }
}

/** The whole contact on one page; [row]: the address that was touched, it comes first. */
@Composable private fun ContactEditor(card: Contacts.Card, row: Long, onClose: () -> Unit, add: List<String>? = null, onSaved: (String, List<Contacts.Line>) -> Unit) { val c = LocalContext.current; val scope = rememberCoroutineScope()
    var name by remember { mutableStateOf(card.name) }; val homes = remember { (listOfNotNull(add?.let { Contacts.Line(emptyList(), StructuredPostal.TYPE_HOME, "", List(6) { "" }, it) }) + card.homes.sortedByDescending { row in it.rows }).toMutableStateList() }; val phones = remember { card.phones.toMutableStateList() }; var wrong by remember { mutableIntStateOf(0) }; var busy by remember { mutableStateOf(false) }
    val changed = name.trim() != card.name.trim() || homes.any { it.changed } || phones.any { it.changed }
    fun save() { busy = true; wrong = 0; val h = homes.toList(); val n = phones.toList(); scope.launch { val r = withContext(NonCancellable + Dispatchers.IO) { try { if (Contacts.save(c, card, name, h, n)) 0 else R.string.contact_changed } catch (e: SecurityException) { R.string.contact_refused } catch (e: Exception) { Log.w("viaro", "contact: ${e.javaClass.simpleName}"); R.string.contact_failed } }; busy = false; if (r == 0) onSaved(name.trim(), h) else wrong = r } }
    val ask = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { if (it) save() else wrong = R.string.contact_refused }
    Dialog(onClose, DialogProperties(usePlatformDefaultWidth = false, decorFitsSystemWindows = false, dismissOnClickOutside = false)) { Surface(Modifier.fillMaxSize()) { Column(Modifier.safeDrawingPadding()) {
        Row(Modifier.padding(8.dp), verticalAlignment = Alignment.CenterVertically) { IconButton(onClose) { Icon(Icons.back, stringResource(R.string.close)) }; Text(stringResource(R.string.contact_edit), Modifier.weight(1f), style = MaterialTheme.typography.titleLarge)
            Button({ if (c.checkSelfPermission(Manifest.permission.WRITE_CONTACTS) == PackageManager.PERMISSION_GRANTED) save() else ask.launch(Manifest.permission.WRITE_CONTACTS) }, Modifier.padding(end = 8.dp), enabled = changed && !busy && name.isNotBlank()) { Text(stringResource(R.string.save)) } }
        if (wrong != 0) Text(stringResource(wrong), Modifier.padding(horizontal = 16.dp, vertical = 4.dp), color = MaterialTheme.colorScheme.error)
        if (wrong == R.string.contact_refused) OutlinedButton({ try { c.startActivity(Intent(android.provider.Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.fromParts("package", c.packageName, null))) } catch (_: Exception) {} }, Modifier.padding(horizontal = 16.dp)) { Text(stringResource(R.string.layer_allow)) }
        Column(Modifier.verticalScroll(rememberScrollState()).padding(horizontal = 16.dp).padding(bottom = 24.dp), Arrangement.spacedBy(8.dp)) {
            if (card.nameRows.isNotEmpty()) Field(name, R.string.edit_field_name, Modifier.fillMaxWidth()) { name = it } else Text(card.name, style = MaterialTheme.typography.titleMedium)
            homes.forEachIndexed { i, l -> fun set(k: Int, t: String) { homes[i] = l.copy(now = l.now.toMutableList().also { it[k] = t }) }
                Kind("home", l, listOf(StructuredPostal.TYPE_HOME, StructuredPostal.TYPE_WORK, StructuredPostal.TYPE_OTHER), { StructuredPostal.getTypeLabel(c.resources, it, "").toString() }, { if (l.rows.isEmpty()) homes.removeAt(i) else homes[i] = l.copy(now = List(6) { "" }) }) { homes[i] = l.copy(type = it) }
                Field(l.now[0], if (l.block) R.string.contact_address else R.string.contact_street, Modifier.fillMaxWidth(), lines = 6) { set(0, it) }; if (l.old[1].isNotEmpty()) Field(l.now[1], R.string.contact_area, Modifier.fillMaxWidth()) { set(1, it) }
                if (!l.block) Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) { Field(l.now[2], R.string.contact_postcode, Modifier.weight(1f)) { set(2, it) }; Field(l.now[3], R.string.contact_town, Modifier.weight(2f)) { set(3, it) } }
                // Canton and country only where the contact has them; after a move they may have to change too.
                if (l.old[4].isNotEmpty()) Field(l.now[4], R.string.contact_region, Modifier.fillMaxWidth()) { set(4, it) }; if (l.old[5].isNotEmpty()) Field(l.now[5], R.string.contact_country, Modifier.fillMaxWidth()) { set(5, it) }
                if (l.gone && l.rows.isNotEmpty()) Text(stringResource(R.string.contact_empty), style = MaterialTheme.typography.bodySmall) }
            TextButton({ homes += Contacts.Line(emptyList(), StructuredPostal.TYPE_HOME, "", List(6) { "" }) }) { SignText("plus", stringResource(R.string.contact_add_home)) }
            phones.forEachIndexed { i, l -> Kind("phone", l, listOf(Phone.TYPE_MOBILE, Phone.TYPE_HOME, Phone.TYPE_WORK), { Phone.getTypeLabel(c.resources, it, "").toString() }, { if (l.rows.isEmpty()) phones.removeAt(i) else phones[i] = l.copy(now = listOf("")) }) { phones[i] = l.copy(type = it) }
                Field(l.now[0], R.string.edit_field_phone, Modifier.fillMaxWidth(), KeyboardType.Phone) { phones[i] = l.copy(now = listOf(it)) }; if (l.gone && l.rows.isNotEmpty()) Text(stringResource(R.string.contact_empty), style = MaterialTheme.typography.bodySmall) }
            TextButton({ phones += Contacts.Line(emptyList(), Phone.TYPE_MOBILE, "", listOf("")) }) { SignText("plus", stringResource(R.string.contact_add_phone)) }
        } } } }
}
@Composable private fun Field(t: String, label: Int, m: Modifier, keys: KeyboardType = KeyboardType.Text, lines: Int = 1, set: (String) -> Unit) = OutlinedTextField(t, { set(it.take(250)) }, m, label = { Text(stringResource(label), maxLines = 1, overflow = TextOverflow.Ellipsis) }, singleLine = lines == 1, maxLines = lines, keyboardOptions = KeyboardOptions(KeyboardCapitalization.Words, keyboardType = keys))
/** "Home", "Work": fixed for what is there, to choose for a new line. */
@Composable private fun Kind(icon: String, l: Contacts.Line, types: List<Int>, label: (Int) -> String, remove: () -> Unit, set: (Int) -> Unit) = Row(Modifier.padding(top = 4.dp), Arrangement.spacedBy(8.dp), Alignment.CenterVertically) {
    if (l.rows.isNotEmpty()) SignText(icon, l.label, Modifier.weight(1f), style = MaterialTheme.typography.titleSmall) else Row(Modifier.weight(1f), Arrangement.spacedBy(8.dp)) { for (t in types) FilterChip(l.type == t, { set(t) }, { Text(label(t)) }) }
    if (!l.gone || l.rows.isEmpty()) IconButton(remove) { Icon(Icons.close, stringResource(R.string.delete)) } }
