package com.presetcam.ui

import com.presetcam.storage.PresetItem
import com.presetcam.storage.PresetSelection as S
import org.junit.Assert.assertEquals
import org.junit.Test

class PresetSelectionLogicTest {
    private val items = (1..9).map { PresetItem(it.toLong(), "P$it", if (it <= 5) "A" else "B",
        "/$it.plut", null, it % 2 == 0, it == 4, it) }

    @Test fun collectionsFavoritesAndVisibility() {
        assertEquals(listOf("Original","P2"), S.filtered(items,"A",true).map { it.name })
        assertEquals(9, S.filtered(items,null,false).size)
        assertEquals(listOf("Original","P2","P4"), S.filtered(items.map { it.copy(hidden=false) },"A",true).map { it.name })
        assertEquals(listOf(S.original), S.filtered(items,"missing",false))
    }
    @Test fun swipeClampsWithinFilteredList() {
        val list = S.filtered(items,"B",true)
        assertEquals("P6", list[S.adjacent(0,1,list.size)].name)
        assertEquals(0, S.adjacent(0,-1,list.size))
        assertEquals(1, S.adjacent(2,-1,list.size))
        assertEquals(2, S.adjacent(2,1,list.size))
        assertEquals(-1, S.adjacent(0,1,0))
    }
    @Test fun prefetchUsesVisibleNeighborsAndSkipsOriginalAndCenter() {
        val list = S.filtered(items,null,false)
        assertEquals(listOf("/1.plut","/2.plut","/3.plut"), S.neighbors(list,0))
        assertEquals(listOf("/1.plut","/2.plut","/3.plut","/6.plut","/7.plut","/8.plut"), S.neighbors(list,4))
        assertEquals(listOf("/6.plut","/7.plut","/8.plut"), S.neighbors(list,list.lastIndex))
    }
}
