package com.presetcam.ui

import com.presetcam.storage.SafImportFilter as Filter
import org.junit.Assert.*
import org.junit.Test

class SafImportFilterTest {
    @Test fun extensionsAndHiddenAncestors() {
        listOf("a.XMP","b.lrtemplate","c.CuBe","Film.zip").forEach { assertTrue(Filter.accepts(it)) }
        listOf("a.zip.tmp","README","._a.xmp",".cache/a.cube","__MACOSX/x.xmp","A/__MACOSX/b.cube")
            .forEach { assertFalse(Filter.accepts(it)) }
    }
    @Test fun collectionFromParentArchiveOrStandaloneFile() {
        assertEquals("Street", Filter.collection("warm.xmp","Street"))
        assertEquals("Film.v2", Filter.collection("Film.v2.ZIP","Street"))
        assertEquals("warm", Filter.collection("warm.xmp",null))
    }
}
