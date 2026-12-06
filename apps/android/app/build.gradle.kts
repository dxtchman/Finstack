plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
    id("org.jetbrains.kotlin.plugin.compose")
}

// The players' libraries: FFmpeg and libmpv for arm64, as core/video/cmake/build-libmpv.sh installs them (CI builds
// them and sets FIREFIN_MEDIA_ROOT; or pass -Pfirefin.mediaRoot=<dir>). Without them the app builds without
// its music and video players.
val mediaRoot: String? = (findProperty("firefin.mediaRoot") as String?) ?: System.getenv("FIREFIN_MEDIA_ROOT")
val mediaJniLibs = layout.buildDirectory.dir("media-jni-libs")

// The release key: CI decodes it from the repository's secrets to a file outside the checkout and hands over its path
// and passwords in FIREFIN_KEYSTORE_FILE, FIREFIN_KEYSTORE_PASSWORD, FIREFIN_KEY_ALIAS and FIREFIN_KEY_PASSWORD.
// Without them (forks, pull requests, a build on your own computer) the release APK is signed with the debug key.
// The build's number: CI's run number, the same one the Linux and Mac apps and the release carry (0.1.<number>).
// A build made by hand is 0.1.0, a development build that never updates itself.
val buildNumber: String = System.getenv("GITHUB_RUN_NUMBER") ?: "0"

val releaseKeyStore: File? = System.getenv("FIREFIN_KEYSTORE_FILE")?.takeIf { it.isNotBlank() }?.let { File(it) }?.takeIf { it.isFile }

android {
    namespace = "com.andy.firefin"
    compileSdk = 35
    // The NDK CI installs; r28 builds 16 KB page-aligned libraries (Android 15+ phones need them).
    ndkVersion = "28.2.13676358"

    defaultConfig {
        applicationId = "com.andy.firefin"
        minSdk = 26
        targetSdk = 35
        versionCode = buildNumber.toInt().coerceAtLeast(1)
        versionName = "0.1.$buildNumber"

        // 64-bit ARM phones (like the S25 Ultra).
        ndk {
            abiFilters += "arm64-v8a"
        }

        // The C++ core: the repository's top-level CMakeLists builds core/, core/audio/ and
        // apps/android/native/ (libfirefin.so) when it sees the Android toolchain.
        externalNativeBuild {
            cmake {
                arguments += listOf(
                    "-DANDROID_STL=c++_static",
                    "-DFIREFIN_BUILD_TESTS=OFF",
                    "-DFIREFIN_BUILD_TOOLS=OFF",
                    "-DFIREFIN_BUILD_AUDIO_TESTS=OFF",
                    "-DFIREFIN_VERSION=0.1.$buildNumber",
                )
                if (mediaRoot != null) {
                    arguments += listOf("-DFIREFIN_WITH_MEDIA=ON", "-DFIREFIN_MEDIA_ROOT=$mediaRoot")
                }
                targets += "firefin"
            }
        }
    }

    externalNativeBuild {
        cmake {
            path = file("../../../CMakeLists.txt")
        }
    }

    // Fixed keys, so each new build installs as an update instead of needing an uninstall.
    signingConfigs {
        getByName("debug") {
            storeFile = rootProject.file("keystore/debug.keystore")
            storePassword = "android"
            keyAlias = "androiddebugkey"
            keyPassword = "android"
        }
        if (releaseKeyStore != null) {
            create("release") {
                storeFile = releaseKeyStore
                storeType = "PKCS12"
                storePassword = System.getenv("FIREFIN_KEYSTORE_PASSWORD")
                keyAlias = System.getenv("FIREFIN_KEY_ALIAS")
                keyPassword = System.getenv("FIREFIN_KEY_PASSWORD")
            }
        }
    }

    buildTypes {
        debug {
            signingConfig = signingConfigs.getByName("debug")
        }
        // The APK you install: the release key when CI has it (so it updates in place), unused code removed.
        release {
            signingConfig = signingConfigs.findByName("release") ?: signingConfigs.getByName("debug")
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions {
        jvmTarget = "17"
    }
    // libfirefin.so needs the players' libraries beside it in the APK.
    sourceSets["main"].jniLibs.srcDir(mediaJniLibs)

    packaging {
        jniLibs {
            useLegacyPackaging = false
            // In case the native build hands the same libraries over too.
            pickFirsts += listOf("**/libmpv.so", "**/libav*.so", "**/libsw*.so")
        }
        resources { excludes += setOf("META-INF/LICENSE*", "META-INF/NOTICE*", "META-INF/DEPENDENCIES") }
    }
    buildFeatures {
        compose = true
    }
    testOptions {
        unitTests.isReturnDefaultValues = true
    }
}

dependencies {
    val composeBom = platform("androidx.compose:compose-bom:2024.12.01")
    implementation(composeBom)
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.foundation:foundation")
    implementation("androidx.compose.animation:animation")
    implementation("androidx.compose.material3:material3")
    implementation("androidx.compose.material:material-icons-extended")
    // Frosted glass (the Glass theme's panels blur what scrolls under them): Android 12+ blur, a plain tint before.

    implementation("androidx.core:core-ktx:1.15.0")
    implementation("androidx.activity:activity-compose:1.9.3")
    implementation("androidx.lifecycle:lifecycle-runtime-ktx:2.8.7")
    implementation("org.jetbrains.kotlinx:kotlinx-coroutines-android:1.9.0")
    // The media session: notification, lock screen, headphone buttons (the core does the playing).
    implementation("androidx.media3:media3-session:1.5.1")
    // WebSockets for remote control (Connect): other devices' commands for this phone come down one.
    implementation("com.squareup.okhttp3:okhttp:4.12.0")

    testImplementation("junit:junit:4.13.2")
    // The real org.json for unit tests (Android's copy is only stubs off the phone).
    testImplementation("org.json:json:20240303")
}

// Copies the players' libraries (only the .so files: lib/ also holds pkgconfig/) to where the APK picks them up.
val copyMediaLibs by tasks.registering(Sync::class) {
    if (mediaRoot != null) from(file("$mediaRoot/lib")) { include("*.so") }
    into(mediaJniLibs.map { it.dir("arm64-v8a") })
}
tasks.matching { it.name.startsWith("merge") && it.name.endsWith("JniLibFolders") }.configureEach {
    dependsOn(copyMediaLibs)
}
