package cc700.app.ui

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.IntrinsicSize
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import cc700.sync.LinkState
import cc700.sync.UnitStatus

@Composable
fun SectionHeader(
    title: String,
    badge: String? = null,
    action: (@Composable () -> Unit)? = null,
) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .padding(start = 16.dp, end = 16.dp, top = 18.dp, bottom = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(
            text = title.uppercase(),
            style = MaterialTheme.typography.labelMedium,
            color = Tok.muted,
        )
        if (badge != null) {
            Spacer(Modifier.width(8.dp))
            Box(
                Modifier
                    .background(Tok.panelAlt, RoundedCornerShape(999.dp))
                    .padding(horizontal = 7.dp, vertical = 1.dp)
            ) {
                Text(badge, color = Tok.text, fontSize = 11.sp, fontWeight = FontWeight.SemiBold)
            }
        }
        Spacer(Modifier.weight(1f))
        action?.invoke()
    }
}

fun LazyListScope.sectionHeader(
    title: String,
    badge: String? = null,
    action: (@Composable () -> Unit)? = null,
) = item { SectionHeader(title, badge, action) }

@Composable
fun CcCard(
    modifier: Modifier = Modifier,
    accentColor: Color? = null,
    containerColor: Color = Tok.panel,
    onClick: (() -> Unit)? = null,
    content: @Composable ColumnScope.() -> Unit,
) {
    Surface(
        modifier = modifier
            .fillMaxWidth()
            .padding(horizontal = 16.dp, vertical = 4.dp)
            .clip(RoundedCornerShape(14.dp))
            .let { if (onClick != null) it.clickable(onClick = onClick) else it },
        shape = RoundedCornerShape(14.dp),
        color = containerColor,
        border = BorderStroke(1.dp, Tok.border),
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .let { m ->
                    if (accentColor != null) {
                        m.drawBehind {
                            drawRect(color = accentColor, topLeft = Offset.Zero, size = Size(4.dp.toPx(), size.height))
                        }
                    } else m
                }
                .padding(
                    start = if (accentColor != null) 18.dp else 14.dp,
                    top = 14.dp,
                    end = 14.dp,
                    bottom = 14.dp,
                ),
            content = content,
        )
    }
}

/** Dashed pill matching the CC700 head unit's SEARCHING / pending state indicator. */
@Composable
fun DashedStatusPill(text: String, color: Color = Tok.warn, modifier: Modifier = Modifier) {
    Box(
        modifier = modifier
            .drawBehind {
                drawRoundRect(
                    color = color,
                    style = Stroke(
                        width = 1.5.dp.toPx(),
                        pathEffect = PathEffect.dashPathEffect(floatArrayOf(8f, 6f), 0f),
                    ),
                    cornerRadius = CornerRadius(999f, 999f),
                )
            }
            .padding(horizontal = 10.dp, vertical = 4.dp)
    ) {
        Text(
            text = text.uppercase(),
            color = color,
            fontSize = 11.sp,
            fontWeight = FontWeight.Bold,
            letterSpacing = 0.5.sp,
        )
    }
}

@Composable
fun SolidStatusPill(text: String, color: Color, modifier: Modifier = Modifier) {
    Box(
        modifier = modifier
            .background(color, RoundedCornerShape(999.dp))
            .padding(horizontal = 10.dp, vertical = 4.dp)
    ) {
        Text(
            text = text.uppercase(),
            color = Tok.bg,
            fontSize = 11.sp,
            fontWeight = FontWeight.Bold,
            letterSpacing = 0.5.sp,
        )
    }
}

data class MetricItem(
    val label: String,
    val value: String,
    val unit: String = "",
    val valueColor: Color = Tok.text,
)

/** Head-unit style 2- or 3-column metric strip separated by vertical hairline dividers. */
@Composable
fun MetricStrip(items: List<MetricItem>, modifier: Modifier = Modifier) {
    if (items.isEmpty()) return
    Row(
        modifier = modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(10.dp))
            .background(Tok.bg)
            .border(1.dp, Tok.divider, RoundedCornerShape(10.dp))
            .height(IntrinsicSize.Min),
    ) {
        items.forEachIndexed { idx, item ->
            if (idx > 0) {
                Box(Modifier.width(1.dp).fillMaxHeight().background(Tok.divider))
            }
            Column(
                modifier = Modifier
                    .weight(1f)
                    .padding(horizontal = 10.dp, vertical = 8.dp),
            ) {
                Text(
                    text = item.label.uppercase(),
                    color = Tok.muted,
                    fontSize = 10.sp,
                    fontWeight = FontWeight.SemiBold,
                    letterSpacing = 0.6.sp,
                    maxLines = 1,
                )
                Spacer(Modifier.height(2.dp))
                Row(verticalAlignment = Alignment.Bottom) {
                    Text(
                        text = item.value,
                        style = MaterialTheme.typography.titleLarge,
                        color = item.valueColor,
                        maxLines = 1,
                    )
                    if (item.unit.isNotEmpty()) {
                        Spacer(Modifier.width(3.dp))
                        Text(
                            text = item.unit,
                            color = Tok.muted,
                            fontSize = 11.sp,
                            fontWeight = FontWeight.Medium,
                            modifier = Modifier.padding(bottom = 2.dp),
                        )
                    }
                }
            }
        }
    }
}

@Composable
fun CapacityBar(label: String, used: Int, total: Int, barColor: Color = Tok.route, modifier: Modifier = Modifier) {
    val safeTotal = total.coerceAtLeast(1)
    val frac = (used.toFloat() / safeTotal).coerceIn(0f, 1f)
    Column(modifier.fillMaxWidth()) {
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            Text(label, color = Tok.muted, fontSize = 12.sp, fontWeight = FontWeight.Medium)
            Text("$used / $total used", color = Tok.text, fontSize = 12.sp, fontWeight = FontWeight.SemiBold)
        }
        Spacer(Modifier.height(5.dp))
        Box(
            Modifier
                .fillMaxWidth()
                .height(6.dp)
                .clip(RoundedCornerShape(999.dp))
                .background(Tok.bg)
        ) {
            Box(
                Modifier
                    .fillMaxWidth(frac)
                    .height(6.dp)
                    .background(barColor)
            )
        }
    }
}

@Composable
fun EmptyStateCard(
    icon: ImageVector,
    title: String,
    body: String,
    actionLabel: String? = null,
    onAction: (() -> Unit)? = null,
) {
    CcCard {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Box(
                Modifier
                    .size(40.dp)
                    .clip(RoundedCornerShape(10.dp))
                    .background(Tok.bg)
                    .border(1.dp, Tok.divider, RoundedCornerShape(10.dp)),
                contentAlignment = Alignment.Center,
            ) {
                Icon(icon, contentDescription = null, tint = Tok.route, modifier = Modifier.size(20.dp))
            }
            Spacer(Modifier.width(12.dp))
            Column(Modifier.weight(1f)) {
                Text(title, style = MaterialTheme.typography.titleMedium, color = Tok.text)
                Spacer(Modifier.height(2.dp))
                Text(body, style = MaterialTheme.typography.bodySmall, color = Tok.muted)
            }
        }
        if (actionLabel != null && onAction != null) {
            Spacer(Modifier.height(12.dp))
            OutlinedButton(onClick = onAction, modifier = Modifier.fillMaxWidth()) {
                Text(actionLabel)
            }
        }
    }
}

/** Destructive actions ask first, with the safe choice as the default filled button (spec 12). */
@Composable
fun ConfirmDialog(
    title: String,
    text: String,
    confirmLabel: String,
    onConfirm: () -> Unit,
    onDismiss: () -> Unit,
) {
    AlertDialog(
        onDismissRequest = onDismiss,
        containerColor = Tok.panel,
        titleContentColor = Tok.text,
        textContentColor = Tok.muted,
        title = { Text(title, style = MaterialTheme.typography.titleLarge) },
        text = { Text(text, style = MaterialTheme.typography.bodyMedium, color = Tok.muted) },
        confirmButton = {
            TextButton(onClick = { onConfirm(); onDismiss() }) {
                Text(confirmLabel, color = Tok.bad, fontWeight = FontWeight.SemiBold)
            }
        },
        dismissButton = {
            Button(onClick = onDismiss) { Text("Cancel") }
        },
    )
}

@Composable
fun SegmentedToggle(
    options: List<String>,
    selectedIndex: Int,
    onSelect: (Int) -> Unit,
    modifier: Modifier = Modifier,
) {
    Row(
        modifier = modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(10.dp))
            .background(Tok.bg)
            .border(1.dp, Tok.divider, RoundedCornerShape(10.dp))
            .padding(4.dp),
        horizontalArrangement = Arrangement.spacedBy(4.dp),
    ) {
        options.forEachIndexed { idx, label ->
            val selected = idx == selectedIndex
            Box(
                modifier = Modifier
                    .weight(1f)
                    .clip(RoundedCornerShape(8.dp))
                    .background(if (selected) Tok.panelAlt else Color.Transparent)
                    .let { if (selected) it.border(1.dp, Tok.route, RoundedCornerShape(8.dp)) else it }
                    .clickable { onSelect(idx) }
                    .padding(vertical = 10.dp),
                contentAlignment = Alignment.Center,
            ) {
                Text(
                    text = label,
                    color = if (selected) Tok.text else Tok.muted,
                    fontSize = 13.sp,
                    fontWeight = if (selected) FontWeight.SemiBold else FontWeight.Medium,
                )
            }
        }
    }
}

@Composable
fun TopConnectionPill(status: UnitStatus, onClick: () -> Unit) {
    val batt = status.hello?.battery
    val (label, dotColor, dashed) = when (status.state) {
        LinkState.NOT_PAIRED -> Triple("Pair unit", Tok.muted, false)
        LinkState.DISCONNECTED -> Triple("Offline", Tok.muted, false)
        LinkState.CONNECTING -> Triple("Connecting", Tok.warn, true)
        LinkState.CONNECTED -> when (status.unitState) {
            1 -> Triple(if (batt != null) "REC · $batt%" else "Recording", Tok.bad, false)
            2 -> Triple(if (batt != null) "PAUSED · $batt%" else "Paused", Tok.warn, false)
            else -> Triple(if (batt != null) "$batt%" else "Connected", Tok.ok, false)
        }
    }
    Row(
        modifier = Modifier
            .clip(RoundedCornerShape(999.dp))
            .background(Tok.panel)
            .let {
                if (dashed) {
                    it.drawBehind {
                        drawRoundRect(
                            color = dotColor,
                            style = Stroke(
                                width = 1.3.dp.toPx(),
                                pathEffect = PathEffect.dashPathEffect(floatArrayOf(6f, 5f), 0f),
                            ),
                            cornerRadius = CornerRadius(999f, 999f),
                        )
                    }
                } else {
                    it.border(1.dp, Tok.border, RoundedCornerShape(999.dp))
                }
            }
            .clickable(onClick = onClick)
            .padding(horizontal = 10.dp, vertical = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Box(Modifier.size(7.dp).clip(CircleShape).background(dotColor))
        Spacer(Modifier.width(6.dp))
        Text(
            text = label,
            color = if (dashed) dotColor else Tok.text,
            fontSize = 12.sp,
            fontWeight = FontWeight.SemiBold,
        )
    }
}
