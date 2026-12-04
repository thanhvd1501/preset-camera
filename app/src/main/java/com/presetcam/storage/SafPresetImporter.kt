package com.presetcam.storage

import android.content.ContentResolver
import android.net.Uri
import android.os.ParcelFileDescriptor
import android.provider.DocumentsContract as Docs
import android.provider.DocumentsContract.Document as Doc
import android.provider.OpenableColumns
import com.presetcam.bridge.BakeProgressCallback
import com.presetcam.bridge.NativeBridge

internal class SafPresetImporter(private val resolver: ContentResolver, private val output: String) {
    private data class Input(val uri: Uri, val name: String, val collection: String)
    data class Summary(val saved: Int, val skipped: Int)

    fun importPresets(uris: List<Uri>, tree: Uri?, progress: BakeProgressCallback): Summary {
        val inputs = ArrayList<Input>()
        var skipped = 0
        fun add(uri: Uri, name: String, parent: String?) {
            if (SafImportFilter.accepts(name)) inputs += Input(uri, name, SafImportFilter.collection(name, parent))
            else skipped++
        }
        fun nameOf(uri: Uri) = resolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use {
            if (it.moveToFirst()) it.getString(0) else null
        }
        for (uri in uris) {
            val name = runCatching { nameOf(uri) }.getOrNull()
            if (name != null) add(uri, name, null) else skipped++
        }
        if (tree != null) {
            val id = Docs.getTreeDocumentId(tree)
            val rootName = nameOf(Docs.buildDocumentUriUsingTree(tree, id)) ?: "Imported"
            val folders = ArrayDeque<Pair<String, String>>()
            val seen = HashSet<String>()
            if (SafImportFilter.visible(rootName)) folders.add(id to rootName)
            while (folders.isNotEmpty()) {
                val (folder, parent) = folders.removeFirst()
                if (!seen.add(folder)) continue
                val children = Docs.buildChildDocumentsUriUsingTree(tree, folder)
                resolver.query(children, arrayOf(Doc.COLUMN_DOCUMENT_ID, Doc.COLUMN_DISPLAY_NAME, Doc.COLUMN_MIME_TYPE),
                    null, null, null)?.use { cursor ->
                    while (cursor.moveToNext()) {
                        val child = cursor.getString(0)
                        val name = cursor.getString(1) ?: continue
                        if (!SafImportFilter.visible(name)) { skipped++; continue }
                        if (cursor.getString(2) == Doc.MIME_TYPE_DIR) folders.add(child to name)
                        else add(Docs.buildDocumentUriUsingTree(tree, child), name, parent)
                    }
                } ?: error("Không đọc được thư mục " + parent)
            }
        }
        var saved = 0
        var completed = 0
        val total = inputs.size
        val (archives, documents) = inputs.partition { it.name.endsWith(".zip", true) }
        val singleArchive = total == 1 && archives.isNotEmpty()
        progress.onProgress(0, if (singleArchive) 0 else total)
        fun bake(batch: List<Input>) {
            val opened = ArrayList<ParcelFileDescriptor>()
            val valid = ArrayList<Input>()
            try {
                for (input in batch) {
                    val fd = runCatching { resolver.openFileDescriptor(input.uri, "r") }.getOrNull()
                    if (fd == null) { skipped++; completed++ }
                    else { opened += fd; valid += input }
                }
                if (valid.isNotEmpty()) {
                    val count = NativeBridge.nativeImportDocuments(opened.map { it.fd }.toIntArray(),
                        valid.map { it.name }.toTypedArray(), valid.map { it.collection }.toTypedArray(), output) { done, _ ->
                        progress.onProgress(completed + done, total)
                    }.coerceAtLeast(0)
                    saved += count
                    skipped += valid.size - count
                    completed += valid.size
                }
                progress.onProgress(completed, total)
            } finally {
                opened.forEach { fd ->
                    try { fd.close() }
                    catch (e: java.io.IOException) { android.util.Log.w("PresetCam", "Closing import descriptor", e) }
                }
            }
        }
        documents.chunked(32).forEach(::bake)
        for (archive in archives) {
            var entries = 0
            val descriptor = runCatching { resolver.openFileDescriptor(archive.uri, "r") }.getOrNull()
            val savedEntries = descriptor?.use {
                NativeBridge.nativeBakeZipArchive(it.fd, archive.collection, output) { done, size ->
                    entries = size
                    if (singleArchive) progress.onProgress(done, size)
                }
            }?.coerceAtLeast(0) ?: 0
            saved += savedEntries
            skipped += if (entries == 0) 1 else entries - savedEntries
            completed++
            if (!singleArchive || entries == 0) progress.onProgress(completed, total)
        }
        return Summary(saved, skipped)
    }
}
