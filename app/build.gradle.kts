plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.kotlin.android)
}

android {
    namespace = "com.presetcam"
    compileSdk = 35
    ndkVersion = libs.versions.ndk.get()
    defaultConfig {
        applicationId = "com.presetcam"
        minSdk = 29
        targetSdk = 35
        versionCode = 1
        versionName = "0.1"
        externalNativeBuild.cmake {
            arguments += listOf("-DCMAKE_CXX_STANDARD=20", "-DANDROID_STL=c++_static",
                "-DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON")
            targets += "presetcam_native"
        }
    }
    buildTypes {
        debug {
            ndk.abiFilters += listOf("arm64-v8a", "x86_64")
        }
        release {
            ndk.abiFilters += "arm64-v8a"
            externalNativeBuild.cmake.arguments += "-DCMAKE_BUILD_TYPE=Release"
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
        }
    }
    externalNativeBuild.cmake {
        path = file("src/main/cpp/CMakeLists.txt")
        version = libs.versions.cmake.get()
    }
    packaging {
        jniLibs {
            useLegacyPackaging = false
        }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}
kotlin.compilerOptions.jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_17)

dependencies {
    testImplementation(libs.junit)
    implementation(libs.core.ktx)
    implementation(libs.activity.ktx)
    implementation(libs.recyclerview)
    implementation(libs.exifinterface)
    implementation(libs.coroutines.android)
    implementation(libs.profileinstaller)
}
