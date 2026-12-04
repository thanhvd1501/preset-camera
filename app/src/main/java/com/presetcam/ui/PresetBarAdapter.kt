package com.presetcam.ui

import android.view.Gravity
import android.view.ViewGroup
import android.widget.*
import androidx.recyclerview.widget.RecyclerView
import com.presetcam.R
import com.presetcam.storage.PresetItem

internal fun android.content.Context.dp(value: Int) = (value * resources.displayMetrics.density + .5f).toInt()

internal class PresetBarAdapter(private val choose: (PresetItem) -> Unit) :
    RecyclerView.Adapter<PresetBarAdapter.Holder>() {
    var items = emptyList<PresetItem>()
    var selected: String? = null
    class Holder(val box: FrameLayout, val label: TextView) : RecyclerView.ViewHolder(box) {
        fun highlight(selected: Boolean) {
            box.isSelected = selected
            label.setTextColor(if (selected) 0xffabffe1.toInt() else -1)
            label.setBackgroundColor(if (selected) 0xeb25483f.toInt() else 0xcc181818.toInt())
        }
    }
    override fun getItemCount() = items.size
    override fun onCreateViewHolder(parent: ViewGroup, viewType: Int): Holder {
        val c = parent.context
        val box = FrameLayout(c).apply {
            val side = resources.getDimensionPixelSize(R.dimen.preset_card_side_margin)
            layoutParams = RecyclerView.LayoutParams(resources.getDimensionPixelSize(R.dimen.preset_card_width),
                resources.getDimensionPixelSize(R.dimen.preset_card_height)).apply { setMargins(side, 0, side, 0) }
        }
        val label = TextView(c).apply {
            gravity = Gravity.CENTER
            setSingleLine()
            ellipsize = android.text.TextUtils.TruncateAt.END
            setPadding(c.dp(4), c.dp(2), c.dp(4), c.dp(2))
        }
        box.addView(label, FrameLayout.LayoutParams(-1, -2, Gravity.BOTTOM))
        val holder = Holder(box, label)
        box.setOnClickListener { items.getOrNull(holder.bindingAdapterPosition)?.let(choose) }
        return holder
    }
    override fun onBindViewHolder(holder: Holder, position: Int) {
        val item = items[position]
        holder.label.text = item.name
        holder.highlight(selected == item.path)
    }
    override fun onViewAttachedToWindow(holder: Holder) {
        items.getOrNull(holder.bindingAdapterPosition)?.let { holder.highlight(selected == it.path) }
    }
}
