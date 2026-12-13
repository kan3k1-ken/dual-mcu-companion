package dev.companion.console.core.gateway

import dev.companion.console.core.model.ConnectionConfig
import dev.companion.console.core.model.DeviceSession
import dev.companion.console.core.model.Role
import java.io.OutputStream
import java.net.InetAddress
import java.net.ServerSocket
import java.util.concurrent.CountDownLatch
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeout
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class LanHttpVideoTest {
    private val gateway = LanHttpGateway()
    private val session = DeviceSession(42, Role.ADMINISTRATOR)

    @Test
    fun `parses exact firmware CRLF frames including a frame larger than 128 KiB`() = runBlocking {
        val frames = listOf(byteArrayOf(-1, -40, 12, -1, -39), ByteArray(160 * 1024) { 19 })
        VideoServer { output ->
            frames.forEach { output.frame(it) }
        }.use { server ->
            val received = mutableListOf<ByteArray>()
            assertEquals(
                GatewayResult.Ok(2),
                gateway.streamVideo(server.config, session, 123, 2, 2) { received.add(it) },
            )
            assertEquals(2, received.size)
            frames.zip(received).forEach { (expected, actual) -> assertArrayEquals(expected, actual) }
            val request = server.request()
            assertTrue(request.contains("GET /api/v1/video?requestId=123&fps=2&frames=2 HTTP/1.1"))
            assertTrue(request.contains("X-Companion-Session-Id: 42", ignoreCase = true))
        }
    }

    @Test
    fun `administrator live session continues beyond thirty frames`() = runBlocking {
        VideoServer { output ->
            repeat(35) { output.frame(byteArrayOf(it.toByte())) }
        }.use { server ->
            var received = 0
            assertEquals(
                GatewayResult.Ok(35),
                gateway.streamVideo(server.config, session, 123, 2, 0) { received++ },
            )
            assertEquals(35, received)
            assertTrue(server.request().contains("frames=0"))
        }
    }

    @Test
    fun `stopping live video closes the connection while waiting for another frame`() = runBlocking {
        val received = CompletableDeferred<Unit>()
        val disconnected = CountDownLatch(1)
        VideoServer(waitForDisconnect = disconnected) { output ->
            output.frame(byteArrayOf(1, 2, 3))
        }.use { server ->
            val stream = launch {
                gateway.streamVideo(server.config, session, 123, 2, 0) { received.complete(Unit) }
            }
            withTimeout(5000) { received.await() }
            stream.cancel()
            withTimeout(2000) { stream.join() }
            assertTrue(withContext(Dispatchers.IO) { disconnected.await(2, TimeUnit.SECONDS) })
            assertTrue(stream.isCancelled)
        }
    }

    @Test
    fun `invalid oversized and truncated frames report malformed responses`() = runBlocking {
        for (part in listOf(
            "--companion-frame\r\nContent-Type: image/jpeg\r\n\r\n",
            "--companion-frame\r\nContent-Length: 1048577\r\n\r\n",
            "--companion-frame\r\nContent-Length: 9\r\n\r\nabc",
        )) {
            VideoServer { output -> output.write(part.toByteArray(Charsets.US_ASCII)) }.use { server ->
                assertEquals(
                    GatewayResult.Malformed,
                    gateway.streamVideo(server.config, session, 123, 2, 1) {},
                )
            }
        }
    }

    @Test
    fun `empty streams cannot report successful capture`() = runBlocking {
        VideoServer { }.use { server ->
            assertEquals(
                GatewayResult.Malformed,
                gateway.streamVideo(server.config, session, 123, 2, 1) {},
            )
        }
    }

    @Test
    fun `device privacy rejection is preserved`() = runBlocking {
        VideoServer(code = 403, contentType = "application/json") { output ->
            output.write("""{"state":"REJECTED","reason":"PRIVACY_DISABLED"}""".toByteArray())
        }.use { server ->
            assertEquals(
                GatewayResult.Rejected("PRIVACY_DISABLED"),
                gateway.streamVideo(server.config, session, 123, 2, 0) {},
            )
        }
    }

    @Test
    fun `members cannot request administrator long sessions`() = runBlocking {
        assertEquals(
            GatewayResult.Rejected("ROLE_REJECTED"),
            gateway.streamVideo(
                ConnectionConfig("http://127.0.0.1:1"),
                DeviceSession(42, Role.AUTHORIZED_MEMBER), 123, 2, 0,
            ) {},
        )
    }

    @Test
    fun `photo enforces the firmware limit with or without a content length`() = runBlocking {
        val limit = 64 * 1024
        for (lengthKnown in listOf(false, true)) {
            val jpeg = ByteArray(limit) { 12 }
            VideoServer(contentType = "image/jpeg", length = limit.takeIf { lengthKnown }) {
                it.write(jpeg)
            }.use { server ->
                val result = gateway.requestPhoto(server.config, session, 123)
                assertTrue(result is GatewayResult.Ok)
                assertArrayEquals(jpeg, (result as GatewayResult.Ok).value)
            }
            VideoServer(contentType = "image/jpeg", length = (limit + 1).takeIf { lengthKnown }) {
                it.write(ByteArray(limit + 1))
            }.use { server ->
                assertEquals(
                    GatewayResult.Malformed,
                    gateway.requestPhoto(server.config, session, 123),
                )
            }
        }
    }

    @Test
    fun `photo requires a nonempty jpeg response and preserves bounded policy errors`() = runBlocking {
        for ((type, body) in listOf("image/jpeg" to "", "text/image/jpeg" to "not a jpeg")) {
            VideoServer(contentType = type) { it.write(body.toByteArray()) }.use { server ->
                assertEquals(GatewayResult.Malformed, gateway.requestPhoto(server.config, session, 123))
            }
        }
        VideoServer(code = 403, contentType = "application/json") {
            it.write("""{"reason":"PRIVACY_DISABLED"}""".toByteArray())
        }.use { server ->
            assertEquals(
                GatewayResult.Rejected("PRIVACY_DISABLED"),
                gateway.requestPhoto(server.config, session, 123),
            )
        }
        VideoServer(code = 403, contentType = "application/json") {
            it.write(ByteArray(4097))
        }.use { server ->
            assertEquals(
                GatewayResult.Rejected("HTTP_403"),
                gateway.requestPhoto(server.config, session, 123),
            )
        }
    }

    private class VideoServer(
        code: Int = 200,
        contentType: String = "multipart/x-mixed-replace; boundary=companion-frame",
        length: Int? = null,
        waitForDisconnect: CountDownLatch? = null,
        body: (OutputStream) -> Unit,
    ) : AutoCloseable {
        private val server = ServerSocket(0, 1, InetAddress.getByName("127.0.0.1"))
        private val executor = Executors.newSingleThreadExecutor()
        val config = ConnectionConfig("http://127.0.0.1:${server.localPort}")
        private val served = executor.submit<String> {
            server.soTimeout = 5000
            server.accept().use { socket ->
                socket.soTimeout = 5000
                val input = socket.getInputStream().bufferedReader(Charsets.US_ASCII)
                val request = StringBuilder()
                while (true) {
                    val line = requireNotNull(input.readLine())
                    if (line.isEmpty()) break
                    request.appendLine(line)
                }
                val output = socket.getOutputStream()
                val contentLength = length?.let { "Content-Length: $it\r\n" }.orEmpty()
                output.write(
                    ("HTTP/1.1 $code Result\r\nContent-Type: $contentType\r\n" +
                        "${contentLength}Connection: close\r\n\r\n").toByteArray(Charsets.US_ASCII),
                )
                body(output)
                output.flush()
                if (waitForDisconnect != null && input.read() == -1) waitForDisconnect.countDown()
                request.toString()
            }
        }

        fun request(): String = served.get(5, TimeUnit.SECONDS)

        override fun close() {
            server.close()
            executor.shutdownNow()
        }
    }

    private companion object {
        fun OutputStream.frame(jpeg: ByteArray) {
            write(
                ("--companion-frame\r\nContent-Type: image/jpeg\r\n" +
                    "Content-Length: ${jpeg.size}\r\n\r\n").toByteArray(Charsets.US_ASCII),
            )
            write(jpeg)
            write("\r\n".toByteArray(Charsets.US_ASCII))
            flush()
        }
    }
}
