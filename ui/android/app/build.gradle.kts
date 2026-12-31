plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.plugin.compose")
}

val root = rootDir.resolve("../..")

android {
    namespace = "io.github.hyoolim.madi"
    compileSdk { version = release(37) { minorApiLevel = 1 } }
    ndkVersion = "29.0.14206865"

    defaultConfig {
        applicationId = "io.github.hyoolim.madi"
        minSdk = 26
        targetSdk = 37
        versionCode = 1
        versionName = "0.1"
        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"
        ndk { abiFilters += listOf("arm64-v8a", "x86_64") }
    }

    // Two apps from the same code. Each has a program of its own
    flavorDimensions += "app"
    productFlavors {
        for (name in listOf("groceries", "habits")) {
            create(name) {
                dimension = "app"
                applicationIdSuffix = ".$name"
                resValue("string", "app_name", name.replaceFirstChar { it.uppercase() })
                buildConfigField("String", "PROGRAM", "\"$name.madi\"")
            }
        }
    }

    buildFeatures {
        compose = true
        buildConfig = true
        resValues = true
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.31.5"
        }
    }

    testOptions { animationsDisabled = true }
}

// Madi reads files, and what's in an app isn't one. So they're packed here, and the app unpacks them
abstract class PackMadi : Zip() {
    @get:OutputDirectory
    abstract val folder: DirectoryProperty
}

val packMadi = tasks.register<PackMadi>("packMadi") {
    folder = layout.buildDirectory.dir("generated/madi")
    destinationDirectory = folder
    archiveFileName = "madi.zip"
    isPreserveFileTimestamps = false
    isReproducibleFileOrder = true

    from(root) { include("stdlib/**/*.madi", "playground/*.madi", "playground/languages/*.madi", "ui/*.madi", "ui/languages/*.madi") }
}

androidComponents {
    onVariants { it.sources.assets?.addGeneratedSourceDirectory(packMadi, PackMadi::folder) }
}

dependencies {
    val compose = platform("androidx.compose:compose-bom:2026.12.00")

    implementation(compose)
    implementation("androidx.activity:activity-compose:1.13.0")
    implementation("androidx.compose.material3:material3")
    implementation("androidx.compose.material3:material3-adaptive-navigation-suite")
    androidTestImplementation(compose)
    androidTestImplementation("androidx.compose.ui:ui-test-junit4")
    androidTestImplementation("androidx.test.ext:junit:1.3.0")
    androidTestImplementation("androidx.test:runner:1.7.0")
    debugImplementation("androidx.compose.ui:ui-test-manifest")
}
