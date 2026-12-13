# U5 BSP Boundary

This directory owns STM32U5 board transport adapters only. Drivers translate
verified HAL-facing display, touch, sensor and communication facts into bounded
application-neutral data. They do not make safety, authorization, profile,
emotion, UI-navigation or actuator-policy decisions.

Pins, buses and device addresses must come from the reviewed board profile and
local hardware evidence. Physical behavior remains HIL-gated.
