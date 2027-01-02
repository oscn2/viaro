import java.util.Properties

// Release key: local.properties may name a file outside this repository ("viaro.signing=/path/to/file"). Without it the debug key is used.
val signingFile = Properties().apply { rootProject.file("local.properties").takeIf { it.exists() }?.inputStream()?.use { load(it) } }.getProperty("viaro.signing")?.let { File(it) }?.takeIf { it.exists() }
fun signingValue(name: String) = Regex("""ext\.$name\s*=\s*["'](.*)["']""").find(signingFile!!.readText())!!.groupValues[1]

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.plugin.compose")
}
android {
    namespace = "app.viaro"
    compileSdk = 37
    ndkVersion = "29.0.14206865"
    defaultConfig {
        applicationId = "app.viaro"  // never change: updates and Obtainium entries depend on it
        minSdk = 26
        targetSdk = 36
        versionCode = 27010205  // yyMMddNN, always higher than the last release
        versionName = "2027.01.02-5"  // equals the release tag without "v"
        ndk { abiFilters += if (project.hasProperty("phone")) listOf("arm64-v8a") else listOf("arm64-v8a", "x86_64") }  // -Pphone: half the size
        externalNativeBuild { cmake { arguments += listOf("-DANDROID_STL=c++_static"); targets += "viaro_jni" } }
    }
    // Viaro's registration at openstreetmap.org. Not a secret: the app proves itself with PKCE. Empty: corrections are not shown.
    val osm = mapOf("release" to "7LgkorkmrmipbTCUsIJU1rf68ucwFTFgUT-5fRcZV38", "debug" to "")
    lint { disable += "MissingTranslation" }  // Spanish only has what the voice says; German is compared by tools/strings_check.py
    externalNativeBuild { cmake { path = file("src/main/cpp/CMakeLists.txt"); version = "3.22.1" } }
    signingConfigs {
        if (signingFile != null) create("viaro") {
            storeFile = signingValue("spropStoreFile").let { f -> File(f).takeIf { it.isAbsolute && it.exists() } ?: File(signingFile.parentFile, File(f).name) }
            storePassword = signingValue("spropStorePassword"); keyAlias = signingValue("spropKeyAlias"); keyPassword = signingValue("spropKeyPassword")
        }
    }
    buildTypes {
        debug { buildConfigField("String", "OSM_CLIENT", "\"${osm["debug"]}\""); signingConfig = signingConfigs.findByName("viaro") ?: signingConfigs.getByName("debug"); externalNativeBuild { cmake { arguments += "-DCMAKE_BUILD_TYPE=RelWithDebInfo" } } }
        release { buildConfigField("String", "OSM_CLIENT", "\"${osm["release"]}\""); isMinifyEnabled = true; isShrinkResources = true; proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "keep.pro"); signingConfig = signingConfigs.findByName("viaro") ?: signingConfigs.getByName("debug") }
    }
    compileOptions { sourceCompatibility = JavaVersion.VERSION_17; targetCompatibility = JavaVersion.VERSION_17 }
    buildFeatures { compose = true; buildConfig = true }
    androidResources { noCompress += listOf("pbf", "viaro") }
}
dependencies {
    implementation("org.maplibre.gl:android-sdk-vulkan-opengl:13.8.1")
    implementation("com.squareup.okhttp3:okhttp:4.12.0")
    implementation(platform("androidx.compose:compose-bom:2026.09.00"))
    implementation("androidx.compose.material3:material3")
    implementation("androidx.activity:activity-compose:1.13.1")
    implementation("androidx.lifecycle:lifecycle-runtime-compose:2.11.1")
    testImplementation("junit:junit:4.13.2")
    testImplementation("org.json:json:20240303")
    testImplementation("net.sf.kxml:kxml2:2.3.0")  // the XML reader Android has itself
}
