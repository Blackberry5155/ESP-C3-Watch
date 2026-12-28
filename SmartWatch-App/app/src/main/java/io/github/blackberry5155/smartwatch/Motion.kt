package io.github.blackberry5155.smartwatch

import androidx.compose.animation.*
import androidx.compose.animation.core.*
import androidx.compose.foundation.interaction.InteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.*
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.composed
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.unit.dp

// Alle Bewegungen der App. Compose hält sich an „Animationen entfernen“ und die Dauer aus den Android-Einstellungen.
internal const val QUICK = 120
internal const val NORMAL = 260
/** Kommt schnell und läuft weich aus. */
internal val Soft = CubicBezierEasing(0.2f, 0f, 0f, 1f)
internal fun <T> soft(ms: Int = NORMAL, delay: Int = 0) = tween<T>(ms, delay, Soft)

/** Seitenwechsel: das Alte verblasst, das Neue gleitet ein. [way] 1: von rechts, -1: von links, 0: nur überblenden. */
internal fun turn(way: Int): ContentTransform =
    ContentTransform(fadeIn(soft(NORMAL - 60, 60)) + slideInHorizontally(soft(NORMAL)) { way * it / 6 },
        fadeOut(soft(QUICK)) + slideOutHorizontally(soft(NORMAL)) { -way * it / 10 }, sizeTransform = null)

/** Wechselt weich, sobald sich [key] ändert; andere Änderungen erscheinen sofort. Der alte Inhalt behält beim Gehen seinen letzten Stand. */
@Composable internal fun <T> Swap(state: T, key: (T) -> Any?, modifier: Modifier = Modifier, space: Int = 8, content: @Composable ColumnScope.(T) -> Unit) =
    AnimatedContent(state, modifier, { fadeIn(soft(NORMAL - 60, 60)) togetherWith fadeOut(soft(QUICK)) using SizeTransform(false) { _, _ -> soft(NORMAL) } }, Alignment.TopStart, "wechsel", key) {
        Column(Modifier.fillMaxWidth(), Arrangement.spacedBy(space.dp)) { content(it) }
    }

private class Last<T>(var value: T?)
/** Klappt auf, solange [value] da ist; beim Zuklappen steht noch der letzte Wert. */
@Composable internal fun <T : Any> Appear(value: T?, content: @Composable (T) -> Unit) {
    val last = remember { Last(value) }
    if (value != null) last.value = value
    AnimatedVisibility(value != null, enter = fadeIn(soft()) + expandVertically(soft()), exit = fadeOut(soft(QUICK)) + shrinkVertically(soft())) { last.value?.let { content(it) } }
}

/** Fortschritt ohne Sprünge; null: Dauer unbekannt. */
@Composable internal fun Bar(progress: Float?) {
    if (progress == null) return LinearProgressIndicator(Modifier.fillMaxWidth())
    val now by animateFloatAsState(progress.coerceIn(0f, 1f), tween(400, easing = LinearOutSlowInEasing), label = "fortschritt")
    LinearProgressIndicator({ now }, Modifier.fillMaxWidth())
}

/** Gibt beim Drücken etwas nach. */
internal fun Modifier.yields(touch: InteractionSource) = composed {
    val pressed by touch.collectIsPressedAsState()
    val size by animateFloatAsState(if (pressed) 0.97f else 1f, spring(0.6f, Spring.StiffnessMedium), label = "druck")
    graphicsLayer { scaleX = size; scaleY = size }
}

/** Kurzer Tick unter dem Finger, wenn sich eine Auswahl ändert. */
@Composable internal fun rememberTick(): () -> Unit {
    val haptic = LocalHapticFeedback.current
    return remember(haptic) { { haptic.performHapticFeedback(HapticFeedbackType.SegmentTick) } }
}
@Composable internal fun rememberSwitchTick(): (Boolean) -> Unit {
    val haptic = LocalHapticFeedback.current
    return remember(haptic) { { on -> haptic.performHapticFeedback(if (on) HapticFeedbackType.ToggleOn else HapticFeedbackType.ToggleOff) } }
}

/** Läuft von 0 bis 1, sobald ein Diagramm erscheint oder [key] wechselt. */
@Composable internal fun growth(vararg key: Any?): State<Float> {
    val a = remember(*key) { Animatable(0f) }
    LaunchedEffect(a) { a.animateTo(1f, tween(650, 80, Soft)) }
    return a.asState()
}
