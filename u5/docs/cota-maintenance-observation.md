# U5 maintenance observations

Default-OFF fixed-pair maintenance retains the existing exclusive USART1 owner and JSONL-v1. `u5_cota_maintenance` is an unauthenticated diagnostic only; exact-source CPH1 and authenticated durable CPA1 remain mandatory. No cryptographic material is logged.

Startup queues one small asynchronous event when a new stage can use the existing TX buffer. After scheduler start UI only publishes atomic facts; the existing persistence owner emits at most every5s while idle, or once per accepted blocked probe after500ms. A live HELLO/result/status buffer is never overwritten. No new task, UART driver, pins, protection changes or relaxed gate.

`uart` bits:reserved,busy,fault,RX-armed,awaiting-command. `rx` counts accepted IRQ bytes. `reason`:0 general;1 eligibility blocked;2 running-image identity unavailable;3 HELLO cryptography refused.

`gate` bits0..19: scheduler-ready,runtime-fault-clear,install-bound,install-idle,no-install-pending,no-rollback-pending,no-admit-work,reader-idle,no-outgoing,snapshot-idle,probe-generation-quiesced,persistence-fault-clear,persistence-clean,UART3-ready,TX-drained,motion-inhibited,USB-only,RNG-ready,runtime-initialized,no-runtime-recovery. Fields are sampled read-only and do not grant permission.

Desktop gates passed: 16/16 production pair/UART tests, public quality gate and clean Release target build. Linker RAM289376/786432B, ROM486392/851456B. Focused TX ownership/default-OFF/gate review found no blocking defect. Runtime timing/stack, source identity and both-board OTA acceptance remain open; a clean verified-checkpoint artifact is required for HIL.
