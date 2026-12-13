#include "u5_w25q128_target_backend.h"
#include "octospi.h"
#include "u5_w25q128_protocol.h"
#include <stddef.h>
#include <string.h>

#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
#include "FreeRTOS.h"
#include "task.h"
#endif

#define W25Q_STATUS_BUSY 0x01U
#define W25Q_STATUS_WEL 0x02U
#define W25Q_CMD_TIMEOUT 100U
#define W25Q_ERASE_TIMEOUT 500U

static bool command(uint8_t instruction, uint32_t address, uint32_t address_mode,
                    uint32_t data_mode, uint32_t count) {
    OSPI_RegularCmdTypeDef c = {0};
    c.OperationType = HAL_OSPI_OPTYPE_COMMON_CFG;
    c.FlashId = HAL_OSPI_FLASH_ID_1;
    c.Instruction = instruction;
    c.InstructionMode = HAL_OSPI_INSTRUCTION_1_LINE;
    c.InstructionSize = HAL_OSPI_INSTRUCTION_8_BITS;
    c.InstructionDtrMode = HAL_OSPI_INSTRUCTION_DTR_DISABLE;
    c.Address = address;
    c.AddressMode = address_mode;
    c.AddressSize = HAL_OSPI_ADDRESS_24_BITS;
    c.AddressDtrMode = HAL_OSPI_ADDRESS_DTR_DISABLE;
    c.AlternateBytesMode = HAL_OSPI_ALTERNATE_BYTES_NONE;
    c.DataMode = data_mode;
    c.DataDtrMode = HAL_OSPI_DATA_DTR_DISABLE;
    c.NbData = count;
    c.DummyCycles = 0U;
    c.DQSMode = HAL_OSPI_DQS_DISABLE;
    c.SIOOMode = HAL_OSPI_SIOO_INST_EVERY_CMD;
    return HAL_OSPI_Command(&hospi1, &c, W25Q_CMD_TIMEOUT) == HAL_OK;
}
static bool read_status(uint8_t *status) {
    if (status == NULL ||
        !command(COMPANION_U5_W25Q128_CMD_READ_STATUS1, 0U, HAL_OSPI_ADDRESS_NONE,
                 HAL_OSPI_DATA_1_LINE, 1U))
        return false;
    return HAL_OSPI_Receive(&hospi1, status, W25Q_CMD_TIMEOUT) == HAL_OK;
}

/* Poll one short status transaction at a time. HAL_OSPI_AutoPolling keeps the
 * caller inside a long peripheral wait; cooperative polling lets the higher
 * priority runtime/UI tasks run between status reads. */
static bool ready(uint8_t match, uint8_t mask, uint32_t timeout) {
    const uint32_t started = HAL_GetTick();
    uint8_t status = 0U;
    do {
        if (!read_status(&status))
            return false;
        if ((status & mask) == match)
            return true;
#if defined(COMPANION_U5_FREERTOS_KERNEL_AVAILABLE) && COMPANION_U5_FREERTOS_KERNEL_AVAILABLE
        taskYIELD();
#endif
    } while ((uint32_t)(HAL_GetTick() - started) < timeout);
    return false;
}
static bool write_enable(void) {
    return command(COMPANION_U5_W25Q128_CMD_WRITE_ENABLE, 0U, HAL_OSPI_ADDRESS_NONE,
                   HAL_OSPI_DATA_NONE, 0U) &&
           ready(W25Q_STATUS_WEL, W25Q_STATUS_WEL, W25Q_CMD_TIMEOUT);
}
static bool read_bytes(uint32_t address, uint8_t *bytes, size_t length) {
    return bytes != NULL && length > 0U && length <= UINT32_MAX &&
           companion_u5_w25q128_range_valid(address, length) &&
           command(COMPANION_U5_W25Q128_CMD_READ_DATA, address, HAL_OSPI_ADDRESS_1_LINE,
                   HAL_OSPI_DATA_1_LINE, (uint32_t)length) &&
           HAL_OSPI_Receive(&hospi1, bytes, W25Q_CMD_TIMEOUT) == HAL_OK;
}
static bool storage_read(void *ctx, uint8_t *bytes, size_t length) {
    (void)ctx;
    return length == COMPANION_U5_FAULT_LOG_STORAGE_BYTES &&
           read_bytes(COMPANION_U5_W25Q128_FAULT_LOG_ADDRESS, bytes, length);
}
static bool recover_peripheral(void) {
    OSPIM_CfgTypeDef manager = {0};
    HAL_OSPI_DLYB_CfgTypeDef delay_block = {0};

    if (HAL_OSPI_DeInit(&hospi1) != HAL_OK || HAL_OSPI_Init(&hospi1) != HAL_OK)
        return false;

    manager.ClkPort = 1U;
    manager.NCSPort = 1U;
    manager.IOLowPort = HAL_OSPIM_IOPORT_1_HIGH;
    if (HAL_OSPIM_Config(&hospi1, &manager, HAL_OSPI_TIMEOUT_DEFAULT_VALUE) != HAL_OK)
        return false;

    delay_block.Units = 0U;
    delay_block.PhaseSel = 0U;
    return HAL_OSPI_DLYB_SetConfig(&hospi1, &delay_block) == HAL_OK;
}

static bool storage_write_transaction(const uint8_t *bytes, size_t length) {
    uint32_t address = COMPANION_U5_W25Q128_FAULT_LOG_ADDRESS;
    size_t left = length;
    uint8_t verify[COMPANION_U5_FAULT_LOG_STORAGE_BYTES];
    const uint8_t *source = bytes;
    if (bytes == NULL || length != COMPANION_U5_FAULT_LOG_STORAGE_BYTES || !write_enable() ||
        !command(COMPANION_U5_W25Q128_CMD_SECTOR_ERASE, address, HAL_OSPI_ADDRESS_1_LINE,
                 HAL_OSPI_DATA_NONE, 0U) ||
        !ready(0U, W25Q_STATUS_BUSY, W25Q_ERASE_TIMEOUT))
        return false;
    while (left != 0U) {
        size_t chunk = 0U;
        if (!companion_u5_w25q128_page_chunk(address, left, &chunk) || !write_enable() ||
            !command(COMPANION_U5_W25Q128_CMD_PAGE_PROGRAM, address, HAL_OSPI_ADDRESS_1_LINE,
                     HAL_OSPI_DATA_1_LINE, (uint32_t)chunk) ||
            HAL_OSPI_Transmit(&hospi1, (uint8_t *)bytes, W25Q_CMD_TIMEOUT) != HAL_OK ||
            !ready(0U, W25Q_STATUS_BUSY, W25Q_CMD_TIMEOUT))
            return false;
        address += (uint32_t)chunk;
        bytes += chunk;
        left -= chunk;
    }
    if (!read_bytes(COMPANION_U5_W25Q128_FAULT_LOG_ADDRESS, verify, sizeof(verify)))
        return false;
    return memcmp(verify, source, length) == 0;
}
static bool storage_write(void *ctx, const uint8_t *bytes, size_t length) {
    (void)ctx;
    if (storage_write_transaction(bytes, length))
        return true;

    /* A blocking HAL timeout leaves hospi1 in HAL_OSPI_STATE_ERROR. The
     * failed log transaction remains rejected; restore the peripheral so the
     * retry policy can attempt the latest in-memory transition later. */
    (void)recover_peripheral();
    return false;
}
bool companion_u5_w25q128_target_backend_init(companion_u5_w25q128_target_backend_t *backend) {
    if (backend == NULL ||
        !command(COMPANION_U5_W25Q128_CMD_READ_JEDEC_ID, 0U, HAL_OSPI_ADDRESS_NONE,
                 HAL_OSPI_DATA_1_LINE, 3U) ||
        HAL_OSPI_Receive(&hospi1, backend->jedec_id, W25Q_CMD_TIMEOUT) != HAL_OK ||
        !companion_u5_w25q128_validate_jedec(backend->jedec_id))
        return false;
    backend->initialized = companion_u5_fault_log_storage_init(&backend->storage, backend,
                                                               storage_read, storage_write);
    return backend->initialized;
}
const companion_u5_fault_log_storage_t *
companion_u5_w25q128_target_backend_storage(const companion_u5_w25q128_target_backend_t *backend) {
    return backend != NULL && backend->initialized ? &backend->storage : NULL;
}
