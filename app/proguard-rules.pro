# Keeps CaptureEngine create/destroy, both process entrypoints and legacy capture methods.
# Includes nativeRendererCameraRotation(long, int) and the CameraThread frame notification.
-keep class com.presetcam.bridge.NativeBridge { *; }
-keep interface com.presetcam.bridge.BakeProgressCallback { *; }
-keepclassmembers class * implements com.presetcam.bridge.BakeProgressCallback {
    public void onProgress(int, int);
}

# Created by AndroidViewModelFactory after configuration changes.
-keepclassmembers class com.presetcam.ui.PresetManagerModel {
    public <init>(android.app.Application);
}
