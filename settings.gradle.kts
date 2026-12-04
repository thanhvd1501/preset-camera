pluginManagement {
    repositories {
        google()
        mavenCentral()
        gradlePluginPortal()
    }
}
dependencyResolutionManagement {
    repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
    repositories {
        google()
        // Shared CI runners can hit Maven Central's rate limit on a cold test cache.
        maven {
            url = uri("https://maven-central.storage-download.googleapis.com/maven2/")
            content {
                includeModule("junit", "junit")
                includeGroup("org.hamcrest")
            }
        }
        mavenCentral()
    }
}
rootProject.name = "PresetCam"
include(":app")
