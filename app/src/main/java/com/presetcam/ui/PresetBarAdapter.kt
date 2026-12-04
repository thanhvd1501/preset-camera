package com.presetcam.ui

import android.view.Gravity
import android.view.ViewGroup
import android.widget.*
import androidx.recyclerview.widget.RecyclerView
import com.presetcam.storage.PresetItem
import java.util.concurrent.Future

internal fun android.content.Context.dp(value: Int) = (value * resources.displayMetrics.density + .5f).toInt()

internal class PresetBarAdapter(private val choose: (PresetItem) -> Unit) :
    RecyclerView.Adapter<PresetBarAdapter.Holder>() {
    var items = emptyList<PresetItem>()
    var selected: String? = null
    class Holder(val box: FrameLayout, val image: ImageView, val label: TextView) : RecyclerView.ViewHolder(box) {
        var task: Future<*>? = null
        var path: String? = null
    }
    override fun getItemCount() = items.size
    override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): Holder {
        val c = parent.context
        val box = FrameLayout(c).apply { layoutParams = RecyclerView.LayoutParams(c.dp(76), c.dp(56)) }
        val image = ImageView(c).apply { scaleType = ImageView.ScaleType.CENTER_CROP }
        val label = TextView(c).apply {
            gravity = Gravity.CENTER
            setSingleLine()
            ellipsize = android.text.TextUtils.TruncateAt.END
            setBackgroundColor(0xbb181818.toInt())
        }
        box.addView(image)
        box.addView(label, FrameLayout.LayoutParams(-1, -2, Gravity.BOTTOM))
        val holder = Holder(box, image, label)
        box.setOnClickListener { items.getOrNull(holder.bindingAdapterPosition)?.let(choose) }
        return holder
    }
    override fun onBindViewHolder(holder: Holder, position: Int) {
        onViewRecycled(holder)
        val item = items[position]
        holder.label.text = item.name
        holder.box.alpha = if (selected == item.path) 1f else .65f
        val path = item.thumb ?: return
        holder.path = path
        val cached = ThumbnailMemoryCache.get(path)
        if (cached != null) holder.image.setImageBitmap(cached)
        else holder.task = ThumbnailMemoryCache.decode(path) { if (holder.path == path) holder.image.setImageBitmap(it) }
    }
    override fun onViewRecycled(holder: Holder) {
        holder.task?.cancel(true)
        holder.task = null
        holder.path = null
        holder.image.setImageDrawable(null)
    }
}
