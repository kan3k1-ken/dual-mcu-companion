# U5 RTOS Boundary

This directory owns the STM32U5 FreeRTOS task, queue, timing and fault-handling
integration. V1 uses ST X-CUBE-FREERTOS v1.6.0 and its pinned FreeRTOS Kernel
V11.2.0 middleware commit. Tasks and queues use bounded, statically owned
storage unless a later reviewed requirement explicitly proves otherwise.

Exactly one task may mutate LVGL objects. ISR paths publish bounded facts only.
