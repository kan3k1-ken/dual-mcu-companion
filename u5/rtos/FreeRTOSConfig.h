#ifndef COMPANION_U5_FREERTOS_CONFIG_H
#define COMPANION_U5_FREERTOS_CONFIG_H

/* Project-owned configuration boundary; kernel headers are supplied by the
 * reviewed X-CUBE-FREERTOS dependency when target provisioning is available. */
#define configCPU_CLOCK_HZ ((unsigned long)160000000UL)
#define configENABLE_TRUSTZONE 0
#define configRUN_FREERTOS_SECURE_ONLY 0
#define configENABLE_FPU 0
#define configENABLE_MPU 0
#define configTICK_RATE_HZ ((unsigned long)1000UL)
#define configMAX_PRIORITIES 8U
#define configMINIMAL_STACK_SIZE 256U
#define configTOTAL_HEAP_SIZE (24U * 1024U)
#define configSUPPORT_STATIC_ALLOCATION 1
#define configSUPPORT_DYNAMIC_ALLOCATION 0
#define configKERNEL_PROVIDED_STATIC_MEMORY 1
#define configCHECK_FOR_STACK_OVERFLOW 2
#define configUSE_MALLOC_FAILED_HOOK 1
#define configUSE_IDLE_HOOK 0
#define configUSE_TICK_HOOK 0
#define configUSE_16_BIT_TICKS 0
#define configMAX_TASK_NAME_LEN 16
#define configUSE_MUTEXES 1
#define configUSE_COUNTING_SEMAPHORES 1
#define configUSE_RECURSIVE_MUTEXES 1
#define configUSE_TIMERS 0
#define configUSE_TRACE_FACILITY 0
#define configUSE_STATS_FORMATTING_FUNCTIONS 0
#define configUSE_PREEMPTION 1
#define configUSE_TIME_SLICING 1
#define configUSE_PASSIVE_IDLE_HOOK 0
#define configUSE_TASK_NOTIFICATIONS 1
#define configUSE_TASK_NOTIFICATIONS_WITH_INDEXED_API 0
#define configUSE_EVENT_GROUPS 1
#define configUSE_STREAM_BUFFERS 1
#define configENABLE_BACKWARD_COMPATIBILITY 0
#define configUSE_MINI_LIST_ITEM 1
#define configUSE_SB_COMPLETED_CALLBACK 0
#define configCHECK_HANDLER_INSTALLATION 1
#define configENABLE_HEAP_PROTECTOR 0
#define configHEAP_CLEAR_MEMORY_ON_FREE 0
#define configQUEUE_REGISTRY_SIZE 0
#define configUSE_CO_ROUTINES 0
#define INCLUDE_xTaskDelayUntil 1
#define INCLUDE_vTaskDelay 1
#define INCLUDE_vTaskSuspend 1
#define INCLUDE_xTaskGetSchedulerState 1
#define INCLUDE_uxTaskGetStackHighWaterMark 1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 0
#define configPRIO_BITS 4
#define configLIBRARY_LOWEST_INTERRUPT_PRIORITY 15U
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY 5U
#define configKERNEL_INTERRUPT_PRIORITY                                                            \
    (configLIBRARY_LOWEST_INTERRUPT_PRIORITY << (8U - configPRIO_BITS))
#define configMAX_SYSCALL_INTERRUPT_PRIORITY                                                       \
    (configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY << (8U - configPRIO_BITS))

void companion_u5_freertos_assert_failed(void);
#define configASSERT(x) ((x) ? (void)0 : companion_u5_freertos_assert_failed())

#endif
