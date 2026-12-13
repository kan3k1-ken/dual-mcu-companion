package dev.companion.console.core.model

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class EmotionCatalogTest {

    @Test
    fun `catalog carries exactly the 21 official keywords`() {
        assertEquals(21, EmotionCatalog.entries.size)
        assertEquals(21, EmotionCatalog.entries.map { it.keyword }.distinct().size)
        // Spot-check the contract table from ui-spec section 4.
        assertEquals("平静", EmotionCatalog.byKeyword("neutral")!!.zhLabel)
        assertEquals(0, EmotionCatalog.byKeyword("neutral")!!.valence)
        assertEquals(200, EmotionCatalog.byKeyword("neutral")!!.arousal)
        assertEquals("震惊", EmotionCatalog.byKeyword("shocked")!!.zhLabel)
        assertEquals(950, EmotionCatalog.byKeyword("shocked")!!.arousal)
        assertEquals("喜爱", EmotionCatalog.byKeyword("loving")!!.zhLabel)
        assertEquals(800, EmotionCatalog.byKeyword("loving")!!.valence)
    }

    @Test
    fun `coordinates stay inside the V and A contract ranges`() {
        EmotionCatalog.entries.forEach { entry ->
            assertTrue("V out of range for ${entry.keyword}", entry.valence in -1000..1000)
            assertTrue("A out of range for ${entry.keyword}", entry.arousal in 0..1000)
        }
    }

    @Test
    fun `mood word follows the quadrant mapping`() {
        // v >= 200: a >= 350 -> 兴奋, else 开心.
        assertEquals("兴奋", EmotionCatalog.moodWord(320, 420))
        assertEquals("兴奋", EmotionCatalog.moodWord(600, 400))
        assertEquals("开心", EmotionCatalog.moodWord(600, 300))
        assertEquals("兴奋", EmotionCatalog.moodWord(200, 350))
        // v <= -200: a >= 350 -> 烦躁, else 低落.
        assertEquals("烦躁", EmotionCatalog.moodWord(-700, 800))
        assertEquals("低落", EmotionCatalog.moodWord(-600, 200))
        assertEquals("低落", EmotionCatalog.moodWord(-200, 349))
        // else: a >= 350 -> 警觉, else 平静.
        assertEquals("警觉", EmotionCatalog.moodWord(100, 850))
        assertEquals("平静", EmotionCatalog.moodWord(0, 200))
        assertEquals("平静", EmotionCatalog.moodWord(199, 349))
    }

}
