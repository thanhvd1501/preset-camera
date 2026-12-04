package com.presetcam.storage

data class PresetItem(val id: Long, val name: String, val collection: String, val path: String?,
                      val thumb: String?, val favorite: Boolean, val hidden: Boolean, val order: Int)

object PresetSelection {
    val original = PresetItem(0, "Original", "", null, null, false, false, -1)

    fun filtered(items: List<PresetItem>, collection: String?, favorites: Boolean) =
        listOf(original) + items.filter { !it.hidden && (!favorites || it.favorite) &&
            (collection == null || it.collection == collection) }

    fun adjacent(position: Int, direction: Int, size: Int) =
        if (size == 0) -1 else (position + direction).coerceIn(0, size - 1)

    fun neighbors(items: List<PresetItem>, center: Int): List<String> =
        ((center - 3).coerceAtLeast(0)..(center + 3).coerceAtMost(items.lastIndex))
            .filter { it != center }.mapNotNull { items[it].path }
}
