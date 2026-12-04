package com.presetcam.ui

import android.app.AlertDialog
import android.app.Application
import android.net.Uri
import android.os.Bundle
import android.view.ViewGroup
import android.widget.*
import androidx.activity.ComponentActivity
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.viewModels
import androidx.core.widget.doAfterTextChanged
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.MutableLiveData
import androidx.recyclerview.widget.LinearLayoutManager
import androidx.recyclerview.widget.RecyclerView
import com.presetcam.bridge.NativeBridge as N
import com.presetcam.storage.*

class PresetManagerModel(app: Application) : AndroidViewModel(app) {
    val repo = PresetRepository(app)
    val items = MutableLiveData<List<PresetItem>>()
    val status = MutableLiveData<String>()
    val progress = MutableLiveData<Pair<Int, Int>?>()
    var busy = false
        private set
    init { reload() }
    private fun reload() = PresetRepository.worker.execute { items.postValue(repo.load()) }
    fun change(operation: () -> Boolean) = PresetRepository.worker.execute {
        if (!runCatching(operation).getOrDefault(false)) status.postValue("Không cập nhật được preset")
        items.postValue(repo.load())
    }
    fun importPresets(uris: List<Uri>, tree: Uri?) {
        if (busy) return
        busy = true
        progress.value = 0 to 0
        PresetRepository.worker.execute {
            try {
                val importer = SafPresetImporter(getApplication<Application>().contentResolver, repo.directory.absolutePath)
                val result = importer.importPresets(uris, tree) { done, total -> progress.postValue(done to total) }
                status.postValue("Đã nhập " + result.saved + " · Bỏ qua " + result.skipped)
            } catch (e: Exception) { status.postValue("Lỗi nhập preset · " + e.localizedMessage) }
            finally {
                items.postValue(repo.load())
                android.os.Handler(android.os.Looper.getMainLooper()).post { busy = false; progress.value = null }
            }
        }
    }
}

class ManagePresetsActivity : ComponentActivity() {
    private val model by viewModels<PresetManagerModel>()
    private val files = registerForActivityResult(ActivityResultContracts.OpenMultipleDocuments()) {
        if (it.isNotEmpty()) model.importPresets(it, null)
    }
    private val folder = registerForActivityResult(ActivityResultContracts.OpenDocumentTree()) {
        if (it != null) model.importPresets(emptyList(), it)
    }
    private lateinit var query: EditText
    private lateinit var favorites: CheckBox
    private val rows = ArrayList<Pair<String, PresetItem?>>()
    private val adapter = object : RecyclerView.Adapter<Row>() {
        override fun getItemCount() = rows.size
        override fun onCreateViewHolder(parent: ViewGroup, viewType: Int) =
            Row(TextView(parent.context).apply { setPadding(dp(16), dp(12), dp(16), dp(12)) })
        override fun onBindViewHolder(holder: Row, position: Int) {
            val (name, item) = rows[position]
            holder.text.text = name
            holder.text.setTextColor(if (item == null) 0xff8adbc8.toInt() else -1)
            holder.text.setOnClickListener { actions(item, item?.name ?: name) }
        }
    }
    private class Row(val text: TextView) : RecyclerView.ViewHolder(text)
    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        val root = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        androidx.core.view.ViewCompat.setOnApplyWindowInsetsListener(root) { v, insets ->
            val bar = insets.getInsets(androidx.core.view.WindowInsetsCompat.Type.systemBars() or
                androidx.core.view.WindowInsetsCompat.Type.displayCutout())
            v.setPadding(bar.left, bar.top, bar.right, bar.bottom)
            insets
        }
        val buttons = LinearLayout(this)
        val chooseFiles = Button(this).apply { text = "Import File / ZIP"; setOnClickListener { files.launch(arrayOf("*/*")) } }
        val chooseTree = Button(this).apply { text = "Import thư mục"; setOnClickListener { folder.launch(null) } }
        buttons.addView(chooseFiles)
        buttons.addView(chooseTree)
        root.addView(buttons)
        query = EditText(this).apply { hint = "Tìm preset hoặc bộ sưu tập"; setSingleLine() }
        favorites = CheckBox(this).apply { text = "Yêu thích" }
        root.addView(query)
        root.addView(favorites)
        val bar = ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal)
        val summary = TextView(this)
        root.addView(bar)
        root.addView(summary)
        root.addView(RecyclerView(this).also {
            it.layoutManager = LinearLayoutManager(this)
            it.adapter = adapter
            it.setHasFixedSize(true)
        })
        setContentView(root)
        query.doAfterTextChanged { refresh() }
        favorites.setOnCheckedChangeListener { _, _ -> refresh() }
        model.items.observe(this) { refresh() }
        model.status.observe(this) { summary.text = it }
        model.progress.observe(this) { p ->
            chooseFiles.isEnabled = p == null
            chooseTree.isEnabled = p == null
            bar.visibility = if (p == null) android.view.View.GONE else android.view.View.VISIBLE
            if (p != null) {
                bar.isIndeterminate = p.second == 0
                bar.max = p.second
                bar.progress = p.first
                summary.text = "${p.first} / ${p.second}"
            } else summary.text = model.status.value
        }
        bar.visibility = if (model.busy) android.view.View.VISIBLE else android.view.View.GONE
    }
    private fun refresh() {
        val term = query.text.toString()
        rows.clear()
        for ((group, presets) in model.items.value.orEmpty().filter {
            (!favorites.isChecked || it.favorite) && (it.name.contains(term, true) || it.collection.contains(term, true))
        }.groupBy { it.collection }) {
            rows += group to null
            presets.forEach { rows += ((if (it.favorite) "★ " else "") + it.name + if (it.hidden) " · Ẩn" else "") to it }
        }
        adapter.notifyDataSetChanged()
    }
    private fun actions(item: PresetItem?, title: String) {
        val members = if (item != null) listOf(item) else model.items.value.orEmpty().filter { it.collection == title }
        if (members.isEmpty()) return
        val favorite = !members.all { it.favorite }
        val hidden = !members.all { it.hidden }
        val options = arrayOf(if (favorite) "Yêu thích" else "Bỏ yêu thích", "Đổi tên",
            if (hidden) "Ẩn khỏi thanh chụp" else "Hiện trên thanh chụp", "Xóa")
        val repo = model.repo
        val indexTitle = if (item == null) "$title · ${members.size} preset" else title
        fun changeMembers(update: (PresetItem) -> Boolean) = model.change {
            var success = true
            for (member in members) if (!update(member)) success = false
            success
        }
        AlertDialog.Builder(this).setTitle(indexTitle).setItems(options) { _, action ->
            when (action) {
                0 -> changeMembers { N.nativeSetFavorite(repo.index, it.id, favorite) }
                1 -> {
                    val input = EditText(this).apply { setSingleLine(); setText(title); selectAll() }
                    AlertDialog.Builder(this).setTitle("Đổi tên").setView(input).setNegativeButton("Hủy", null)
                        .setPositiveButton("Lưu") { _, _ ->
                            val name = input.text.toString().trim()
                            if (name.isNotEmpty()) model.change {
                                if (item == null) N.nativeRenameCollection(repo.index, title, name)
                                else N.nativeRenamePreset(repo.index, item.id, name)
                            }
                        }.show()
                }
                2 -> changeMembers { N.nativeSetHidden(repo.index, it.id, hidden) }
                3 -> AlertDialog.Builder(this).setMessage("Xóa $indexTitle?").setNegativeButton("Hủy", null)
                    .setPositiveButton("Xóa") { _, _ -> changeMembers(repo::delete) }.show()
            }
        }.show()
    }
}
