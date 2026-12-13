# U5 local recovery without BOOT

Normal remote paired OTA uses the application coordinator and never requires
the BOOT button. This entry is a separate local commissioning recovery path on
the existing USART1 PA9/PA10, 115200 8N1 USB serial connection.

When no MCUboot swap is pending and both Admission pages and the install journal
are erased, MCUboot listens for at most 250 ms after reset. Only the complete
CRC-checked NACK control frame with value `0x31524342` arms recovery. Its ACK
does not erase or program Flash. Partial frames, noise, and damaged requests
cannot extend that deadline. The physical BOOT path remains available.

The maintenance sender opens the serial port with DTR/RTS disabled before a
separately scoped reset. With `-SoftwareEntry` it probes for at most 10 seconds,
then sends image frames only after the exact entry ACK. Existing recovery
accepts an entire Secondary image; MCUboot subsequently verifies its signature,
security counter, and swap state. The probe is a local physical maintenance
mechanism, not authenticated paired-package admission and not a network API.

The hardware runner owns that reset and must execute it after the sender opens
COM24, while it is sending entry frames. Starting the sender alone on a running
application does not reset the MCU and cannot prove recovery. The connected
ST-Link can supply this commissioning reset without a physical BOOT button.

Occupied durable paired records close this automatic entry. No Admission,
Trust, rollback floor, bootloader, or Primary programmer write is added.
Desktop and physical acceptance must be recorded separately.
