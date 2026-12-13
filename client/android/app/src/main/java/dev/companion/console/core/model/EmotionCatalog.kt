package dev.companion.console.core.model

/**
 * The 21 official XiaoZhi emotion keywords with their Chinese labels and the
 * contract V/A coordinates from ui-spec section 4 (V: -1000..1000,
 * A: 0..1000). Coordinates are suggested values and may be recalibrated when
 * the firmware emotion channel lands; the catalog itself is the single source
 * both the mood UI and the unit tests read.
 */
data class EmotionEntry(
    val keyword: String,
    val zhLabel: String,
    val valence: Int,
    val arousal: Int,
)

object EmotionCatalog {

    val entries: List<EmotionEntry> = listOf(
        EmotionEntry("neutral", "平静", 0, 200),
        EmotionEntry("thinking", "思考", 50, 400),
        EmotionEntry("happy", "开心", 600, 400),
        EmotionEntry("winking", "眨眼", 500, 500),
        EmotionEntry("laughing", "大笑", 700, 750),
        EmotionEntry("cool", "酷", 300, 250),
        EmotionEntry("funny", "搞笑", 600, 600),
        EmotionEntry("relaxed", "放松", 400, 100),
        EmotionEntry("sad", "难过", -600, 200),
        EmotionEntry("delicious", "美味", 650, 300),
        EmotionEntry("angry", "生气", -700, 800),
        EmotionEntry("kissy", "亲亲", 800, 450),
        EmotionEntry("crying", "哭泣", -800, 500),
        EmotionEntry("confident", "自信", 500, 450),
        EmotionEntry("loving", "喜爱", 800, 350),
        EmotionEntry("sleepy", "困倦", -100, 80),
        EmotionEntry("embarrassed", "尴尬", -200, 600),
        EmotionEntry("silly", "傻气", 350, 550),
        EmotionEntry("surprised", "惊讶", 100, 850),
        EmotionEntry("confused", "困惑", -150, 450),
        EmotionEntry("shocked", "震惊", -100, 950),
    )

    fun byKeyword(keyword: String): EmotionEntry? =
        entries.firstOrNull { it.keyword == keyword }

    /**
     * Quadrant mood word for the 2D emotion plane (V x A):
     * v >= 200 -> a >= 350 兴奋 else 开心;
     * v <= -200 -> a >= 350 烦躁 else 低落;
     * otherwise -> a >= 350 警觉 else 平静.
     */
    fun moodWord(valence: Int, arousal: Int): String = when {
        valence >= 200 -> if (arousal >= 350) "兴奋" else "开心"
        valence <= -200 -> if (arousal >= 350) "烦躁" else "低落"
        else -> if (arousal >= 350) "警觉" else "平静"
    }

}
