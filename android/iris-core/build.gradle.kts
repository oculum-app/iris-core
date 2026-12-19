import java.util.Properties

plugins {
    id("com.android.library")
}

// OpenCV Android SDK location: -Popencv.sdk.dir, local.properties (opencv.sdk.dir) or env OPENCV_ANDROID_SDK
val localProps = Properties().apply {
    val f = rootProject.file("local.properties")
    if (f.exists()) f.inputStream().use { load(it) }
}
val opencvSdk: String = (findProperty("opencv.sdk.dir") as String?)
    ?: localProps.getProperty("opencv.sdk.dir")
    ?: System.getenv("OPENCV_ANDROID_SDK")
    ?: throw GradleException(
        "Set opencv.sdk.dir in android/local.properties to the unpacked OpenCV Android SDK " +
        "(https://github.com/opencv/opencv/releases, opencv-4.14.0-android-sdk.zip)")

android {
    namespace = "app.oculum.iris"
    compileSdk = 36

    defaultConfig {
        minSdk = 24
        consumerProguardFiles("consumer-rules.pro")
        ndk { abiFilters += listOf("arm64-v8a", "armeabi-v7a") }
        externalNativeBuild {
            cmake {
                arguments += listOf(
                    "-DOpenCV_DIR=$opencvSdk/sdk/native/jni",
                    "-DANDROID_STL=c++_shared",
                )
                cppFlags += "-std=c++17"
            }
        }
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.22.1"
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}
