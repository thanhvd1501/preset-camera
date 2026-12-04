package com.presetcam.storage

object SafImportFilter {
    fun visible(path: String) = path.replace('\\', '/').split('/').none { it.startsWith(".") || it == "__MACOSX" }
    fun accepts(name: String) = visible(name) && name.substringAfterLast('.', "").lowercase() in
        setOf("xmp", "lrtemplate", "cube", "zip")
    fun collection(name: String, parent: String?) = when {
        name.endsWith(".zip", true) -> name.dropLast(4)
        !parent.isNullOrBlank() -> parent
        else -> name.substringBeforeLast('.')
    }.ifBlank { "Imported" }
}
