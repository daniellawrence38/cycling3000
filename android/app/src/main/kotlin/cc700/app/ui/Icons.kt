package cc700.app.ui

import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.graphics.vector.path
import androidx.compose.ui.unit.dp

/** Crisp 24dp vector icons modeled after the CC700 Pro head unit icon set (ui/icons/icons.json). */
object CcIcons {
    private val stroke = SolidColor(Color.Black)

    private inline fun stroked(name: String, block: ImageVector.Builder.() -> Unit): ImageVector =
        ImageVector.Builder(name = name, defaultWidth = 24.dp, defaultHeight = 24.dp, viewportWidth = 24f, viewportHeight = 24f)
            .apply(block).build()

    private fun ImageVector.Builder.sPath(strokeWidth: Float = 2f, block: androidx.compose.ui.graphics.vector.PathBuilder.() -> Unit) {
        path(
            fill = null,
            stroke = stroke,
            strokeLineWidth = strokeWidth,
            strokeLineCap = StrokeCap.Round,
            strokeLineJoin = StrokeJoin.Round,
            pathBuilder = block,
        )
    }

    // Navigation & primary tabs
    val Unit: ImageVector by lazy {
        stroked("Unit") {
            sPath {
                // Head-unit bezel
                moveTo(7f, 2.5f); lineTo(17f, 2.5f)
                arcTo(2f, 2f, 0f, false, true, 19f, 4.5f)
                lineTo(19f, 19.5f)
                arcTo(2f, 2f, 0f, false, true, 17f, 21.5f)
                lineTo(7f, 21.5f)
                arcTo(2f, 2f, 0f, false, true, 5f, 19.5f)
                lineTo(5f, 4.5f)
                arcTo(2f, 2f, 0f, false, true, 7f, 2.5f); close()
            }
            sPath(1.6f) {
                // Inner display line & bottom cue
                moveTo(8f, 6.5f); lineTo(16f, 6.5f); lineTo(16f, 15.5f); lineTo(8f, 15.5f); close()
                moveTo(10.5f, 18.5f); lineTo(13.5f, 18.5f)
            }
        }
    }

    val Workouts: ImageVector by lazy {
        stroked("Workouts") {
            sPath {
                moveTo(13f, 2f); lineTo(5f, 14f); lineTo(11f, 14f); lineTo(10f, 22f)
                lineTo(18f, 10f); lineTo(12f, 10f); close()
            }
        }
    }

    val Routes: ImageVector by lazy {
        stroked("Routes") {
            sPath {
                // Start circle (6,19), end circle (18,5), S-curve path
                moveTo(8f, 19f); arcTo(2f, 2f, 0f, true, true, 4f, 19f); arcTo(2f, 2f, 0f, true, true, 8f, 19f)
                moveTo(20f, 5f); arcTo(2f, 2f, 0f, true, true, 16f, 5f); arcTo(2f, 2f, 0f, true, true, 20f, 5f)
                moveTo(8f, 19f); lineTo(15f, 19f)
                arcTo(3f, 3f, 0f, false, false, 15f, 13f)
                lineTo(9f, 13f)
                arcTo(3f, 3f, 0f, false, true, 9f, 7f)
                lineTo(16f, 7f)
            }
        }
    }

    val Rides: ImageVector by lazy {
        stroked("Rides") {
            sPath {
                moveTo(5f, 21f); lineTo(5f, 4f)
                moveTo(5f, 4f); lineTo(18f, 4f); lineTo(15.5f, 8.5f); lineTo(18f, 13f); lineTo(5f, 13f)
            }
        }
    }

    val Settings: ImageVector by lazy {
        stroked("Settings") {
            sPath {
                // 3 clean horizontal sliders
                moveTo(4f, 6f); lineTo(20f, 6f)
                moveTo(4f, 12f); lineTo(20f, 12f)
                moveTo(4f, 18f); lineTo(20f, 18f)
            }
            sPath(2.4f) {
                moveTo(9f, 4f); lineTo(9f, 8f)
                moveTo(15f, 10f); lineTo(15f, 14f)
                moveTo(10f, 16f); lineTo(10f, 20f)
            }
        }
    }

    // Actions & telemetry
    val Back: ImageVector by lazy {
        stroked("Back") { sPath { moveTo(15f, 5f); lineTo(8f, 12f); lineTo(15f, 19f) } }
    }

    val ChevronRight: ImageVector by lazy {
        stroked("ChevronRight") { sPath { moveTo(9f, 5f); lineTo(16f, 12f); lineTo(9f, 19f) } }
    }

    val Close: ImageVector by lazy {
        stroked("Close") { sPath { moveTo(6f, 6f); lineTo(18f, 18f); moveTo(18f, 6f); lineTo(6f, 18f) } }
    }

    val Plus: ImageVector by lazy {
        stroked("Plus") { sPath { moveTo(12f, 5f); lineTo(12f, 19f); moveTo(5f, 12f); lineTo(19f, 12f) } }
    }

    val Minus: ImageVector by lazy {
        stroked("Minus") { sPath { moveTo(5f, 12f); lineTo(19f, 12f) } }
    }

    val Refresh: ImageVector by lazy {
        stroked("Refresh") {
            sPath {
                moveTo(20f, 12f); arcTo(8f, 8f, 0f, true, true, 17.4f, 6.1f)
                moveTo(20f, 4f); lineTo(20f, 9f); lineTo(15f, 9f)
            }
        }
    }

    val Send: ImageVector by lazy {
        stroked("Send") {
            sPath {
                moveTo(12f, 16f); lineTo(12f, 4f)
                moveTo(7f, 9f); lineTo(12f, 4f); lineTo(17f, 9f)
                moveTo(4f, 17f); lineTo(4f, 19f); lineTo(20f, 19f); lineTo(20f, 17f)
            }
        }
    }

    val Delete: ImageVector by lazy {
        stroked("Delete") {
            sPath {
                moveTo(4f, 7f); lineTo(20f, 7f)
                moveTo(9f, 7f); lineTo(9f, 4f); lineTo(15f, 4f); lineTo(15f, 7f)
                moveTo(6f, 7f); lineTo(7f, 20f); lineTo(17f, 20f); lineTo(18f, 7f)
                moveTo(10f, 11f); lineTo(10f, 16f)
                moveTo(14f, 11f); lineTo(14f, 16f)
            }
        }
    }

    val Check: ImageVector by lazy {
        stroked("Check") { sPath { moveTo(5f, 12.5f); lineTo(9.5f, 17f); lineTo(19f, 7f) } }
    }

    val Warning: ImageVector by lazy {
        stroked("Warning") {
            sPath {
                moveTo(12f, 3.5f); lineTo(21.5f, 20f); lineTo(2.5f, 20f); close()
                moveTo(12f, 10f); lineTo(12f, 14.5f)
                moveTo(12f, 17.2f); lineTo(12f, 17.6f)
            }
        }
    }

    val Clipboard: ImageVector by lazy {
        stroked("Clipboard") {
            sPath {
                moveTo(9f, 4f); lineTo(15f, 4f); lineTo(15f, 7f); lineTo(9f, 7f); close()
                moveTo(9f, 5.5f); lineTo(6f, 5.5f); lineTo(6f, 20.5f); lineTo(18f, 20.5f); lineTo(18f, 5.5f); lineTo(15f, 5.5f)
                moveTo(9f, 12f); lineTo(15f, 12f)
                moveTo(9f, 16f); lineTo(13f, 16f)
            }
        }
    }

    val Folder: ImageVector by lazy {
        stroked("Folder") {
            sPath {
                moveTo(3f, 6f); lineTo(9f, 6f); lineTo(11f, 8.5f); lineTo(21f, 8.5f)
                lineTo(21f, 19f); lineTo(3f, 19f); close()
            }
        }
    }

    val Bluetooth: ImageVector by lazy {
        stroked("Bluetooth") {
            sPath {
                moveTo(6.5f, 7.5f); lineTo(17.5f, 16.5f); lineTo(12f, 21f); lineTo(12f, 3f)
                lineTo(17.5f, 7.5f); lineTo(6.5f, 16.5f)
            }
        }
    }

    val Battery: ImageVector by lazy {
        stroked("Battery") {
            sPath {
                moveTo(3f, 7f); lineTo(18f, 7f)
                arcTo(1.5f, 1.5f, 0f, false, true, 19.5f, 8.5f)
                lineTo(19.5f, 15.5f)
                arcTo(1.5f, 1.5f, 0f, false, true, 18f, 17f)
                lineTo(3f, 17f)
                arcTo(1.5f, 1.5f, 0f, false, true, 1.5f, 15.5f)
                lineTo(1.5f, 8.5f)
                arcTo(1.5f, 1.5f, 0f, false, true, 3f, 7f); close()
                moveTo(22f, 10f); lineTo(22f, 14f)
            }
        }
    }

    val Climb: ImageVector by lazy {
        stroked("Climb") {
            sPath {
                moveTo(2f, 19f); lineTo(9f, 7f); lineTo(13.5f, 14f); lineTo(16.5f, 10f); lineTo(22f, 19f); close()
            }
        }
    }

    val Key: ImageVector by lazy {
        stroked("Key") {
            sPath {
                moveTo(11f, 11f); arcTo(4f, 4f, 0f, true, true, 3f, 11f); arcTo(4f, 4f, 0f, true, true, 11f, 11f)
                moveTo(11f, 11f); lineTo(21f, 11f); lineTo(21f, 15f)
                moveTo(17.5f, 11f); lineTo(17.5f, 14f)
            }
        }
    }

    val Clock: ImageVector by lazy {
        stroked("Clock") {
            sPath {
                moveTo(21f, 12f); arcTo(9f, 9f, 0f, true, true, 3f, 12f); arcTo(9f, 9f, 0f, true, true, 21f, 12f)
                moveTo(12f, 7f); lineTo(12f, 12f); lineTo(15.5f, 14f)
            }
        }
    }

    val LinkOff: ImageVector by lazy {
        stroked("LinkOff") {
            sPath {
                moveTo(9f, 15f); lineTo(7.5f, 16.5f); arcTo(3.5f, 3.5f, 0f, false, true, 2.5f, 11.5f); lineTo(5.5f, 8.5f)
                moveTo(15f, 9f); lineTo(16.5f, 7.5f); arcTo(3.5f, 3.5f, 0f, false, true, 21.5f, 12.5f); lineTo(18.5f, 15.5f)
                moveTo(4f, 4f); lineTo(20f, 20f)
            }
        }
    }

    val Sparkles: ImageVector by lazy {
        stroked("Sparkles") {
            sPath {
                moveTo(12f, 3f); lineTo(13.8f, 8.2f); lineTo(19f, 10f); lineTo(13.8f, 11.8f); lineTo(12f, 17f)
                lineTo(10.2f, 11.8f); lineTo(5f, 10f); lineTo(10.2f, 8.2f); close()
                moveTo(19f, 15f); lineTo(19.7f, 17.3f); lineTo(22f, 18f); lineTo(19.7f, 18.7f); lineTo(19f, 21f)
                lineTo(18.3f, 18.7f); lineTo(16f, 18f); lineTo(18.3f, 17.3f); close()
            }
        }
    }

    val Location: ImageVector by lazy {
        stroked("Location") {
            sPath {
                moveTo(12f, 21f); lineTo(12f, 21f)
                moveTo(12f, 21f)
                curveTo(12f, 21f, 6f, 15.8f, 6f, 11f)
                arcTo(6f, 6f, 0f, true, true, 18f, 11f)
                curveTo(18f, 15.8f, 12f, 21f, 12f, 21f); close()
                moveTo(14f, 11f); arcTo(2f, 2f, 0f, true, true, 10f, 11f); arcTo(2f, 2f, 0f, true, true, 14f, 11f)
            }
        }
    }

    val Download: ImageVector by lazy {
        stroked("Download") {
            sPath {
                moveTo(12f, 4f); lineTo(12f, 15f)
                moveTo(7f, 10f); lineTo(12f, 15f); lineTo(17f, 10f)
                moveTo(4f, 17f); lineTo(4f, 19.5f); lineTo(20f, 19.5f); lineTo(20f, 17f)
            }
        }
    }

    val Share: ImageVector by lazy {
        stroked("Share") {
            sPath {
                moveTo(20f, 5f); arcTo(2.5f, 2.5f, 0f, true, true, 15f, 5f); arcTo(2.5f, 2.5f, 0f, true, true, 20f, 5f)
                moveTo(9f, 12f); arcTo(2.5f, 2.5f, 0f, true, true, 4f, 12f); arcTo(2.5f, 2.5f, 0f, true, true, 9f, 12f)
                moveTo(20f, 19f); arcTo(2.5f, 2.5f, 0f, true, true, 15f, 19f); arcTo(2.5f, 2.5f, 0f, true, true, 20f, 19f)
                moveTo(8.7f, 10.8f); lineTo(15.3f, 6.2f)
                moveTo(8.7f, 13.2f); lineTo(15.3f, 17.8f)
            }
        }
    }

    val ExternalLink: ImageVector by lazy {
        stroked("ExternalLink") {
            sPath {
                moveTo(14f, 4f); lineTo(20f, 4f); lineTo(20f, 10f)
                moveTo(10f, 14f); lineTo(20f, 4f)
                moveTo(18f, 13f); lineTo(18f, 19.5f); lineTo(4.5f, 19.5f); lineTo(4.5f, 6f); lineTo(11f, 6f)
            }
        }
    }
}
