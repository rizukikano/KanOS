#include "sdmmc.h"

#include "gpio.h"
#include "regs.h"
#include "timing.h"
#include "updater.h"

#define SD_BASE 0x60020000u
#define INTERNAL_BASE 0x60030000u
#define MMC_CTRL 0x00u
#define MMC_PWREN 0x04u
#define MMC_CLKDIV 0x08u
#define MMC_CLKSRC 0x0Cu
#define MMC_CLKENA 0x10u
#define MMC_TMOUT 0x14u
#define MMC_CTYPE 0x18u
#define MMC_BLKSIZ 0x1Cu
#define MMC_BYTCNT 0x20u
#define MMC_INTMASK 0x24u
#define MMC_CMDARG 0x28u
#define MMC_CMD 0x2Cu
#define MMC_RESP0 0x30u
#define MMC_RINTSTS 0x44u
#define MMC_STATUS 0x48u
#define MMC_FIFOTH 0x4Cu
#define MMC_FIFO 0x200u

#define CMD_START (1u << 31)
#define CMD_USE_HOLD (1u << 29)
#define CMD_CLOCK_ONLY (1u << 21)
#define CMD_INITIALISE (1u << 15)
#define CMD_STOP_ABORT (1u << 14)
#define CMD_WAIT_PREVIOUS (1u << 13)
#define CMD_WRITE (1u << 10)
#define CMD_DATA (1u << 9)
#define CMD_CHECK_CRC (1u << 8)
#define CMD_LONG (1u << 7)
#define CMD_RESPONSE (1u << 6)
#define CMD_BASE (CMD_START | CMD_USE_HOLD | CMD_WAIT_PREVIOUS)

#define INT_RESPONSE_ERROR (1u << 1)
#define INT_COMMAND_DONE (1u << 2)
#define INT_DATA_OVER (1u << 3)
#define INT_RESPONSE_CRC (1u << 6)
#define INT_DATA_CRC (1u << 7)
#define INT_RESPONSE_TIMEOUT (1u << 8)
#define INT_DATA_TIMEOUT (1u << 9)
#define INT_HOST_TIMEOUT (1u << 10)
#define INT_FIFO_ERROR (1u << 11)
#define INT_HARDWARE_LOCKED (1u << 12)
#define INT_START_BIT (1u << 13)
#define INT_END_BIT (1u << 15)
#define INT_DATA_ERRORS                                                                      \
    (INT_DATA_CRC | INT_DATA_TIMEOUT | INT_HOST_TIMEOUT | INT_FIFO_ERROR | INT_START_BIT | \
     INT_END_BIT)
#define INT_ALL 0xFFFFFFFFu

#define STATUS_FIFO_EMPTY (1u << 2)
#define STATUS_FIFO_FULL (1u << 3)
#define CARD_READY_FOR_DATA (1u << 8)
#define CARD_STATE_SHIFT 9
#define CARD_STATE_MASK 0xFu
#define CARD_STATE_TRANSFER 4u
#define STATUS_CARD_BUSY (1u << 9)
#define STATUS_FIFO_COUNT_SHIFT 17
#define STATUS_FIFO_COUNT_MASK 0x1FFFu

#define CTRL_RESET_ALL 0x7u
#define CTRL_FIFO_RESET 0x2u
#define FIFOTH_VALUE 0x300F0010u
#define TMOUT_VALUE 0xFFFFFF40u
#define CLKENA_ON 0x00010001u
#define CTYPE_4_BIT 0x1u

#define CRU_MMC_DIVIDERS (CRU_BASE + 0x30u)
#define CRU_DIVIDER_IDENTIFY 0x009F009Fu
#define CRU_DIVIDER_TRANSFER 0x009F0080u
#define INTERNAL_DIVIDER_SHIFT 8
#define GRF_INTERNAL_PINS_A (GRF_BASE + 0x00u)
#define GRF_INTERNAL_PINS_B (GRF_BASE + 0x04u)
#define GRF_INTERNAL_PINS_C (GRF_BASE + 0x24u)
#define INTERNAL_PINS_A 0xFFFF5555u
#define INTERNAL_PINS_B 0x003F0015u
#define INTERNAL_PINS_C 0x00C00040u
#define MMC_OCR_REQUEST 0x40FF8000u
#define MMC_OCR_READY (1u << 31)
#define MMC_OCR_SECTORS (1u << 30)
#define CRU_GATE_BASE (CRU_BASE + 0x80u)
#define CRU_RESET_BASE (CRU_BASE + 0xC0u)

enum {
    GATE_SD_BUS = 0x18,
    GATE_SD_CARD_CLOCK = 0x6B,
    RESET_SD = 0x12,
    GATE_INTERNAL_BUS = 0x19,
    GATE_INTERNAL_CARD_CLOCK = 0x6C,
    RESET_INTERNAL = 0x11,
    INTERNAL_FIRMWARE_START = 0x2000,
    MMC_ADDRESS = 2,
    MMC_POWER_UP_MS = 1000,
    CMD_GO_IDLE = 0,
    CMD_MMC_POWER_UP = 1,
    CMD_ALL_SEND_CID = 2,
    CMD_MMC_SET_ADDRESS = 3,
    CMD_SELECT = 7,
    CMD_SET_BLOCK_LENGTH = 16,
    CMD_STOP_TRANSMISSION = 12,
    CMD_READ_SINGLE = 17,
    CMD_READ_MULTIPLE = 18,
    CMD_SEND_STATUS = 13,
    CMD_WRITE_SINGLE = 24,
    CMD_WRITE_MULTIPLE = 25,
    WRITE_SETTLE_TIMEOUT_MS = 1000,
    BLOCK_BYTES = 512,
    BLOCK_WORDS = BLOCK_BYTES / 4,
    COMMAND_TIMEOUT_MS = 100,
    BUSY_TIMEOUT_MS = 1000,
    DATA_TIMEOUT_MS = 500,
    SETTLE_MS = 2,
    FIRST_DATA_PIN = 5,
    LAST_DATA_PIN = 10
};

static const Pin CARD_DETECT = {0, 11};

typedef struct Drive {
    uint32_t base;
    SdCard card;
    bool ready;
} Drive;

static Drive removable;
static Drive internal;
static Drive *drive;

static uint32_t mmc_read(uint32_t offset)
{
    return REG(drive->base + offset);
}

static void mmc_write(uint32_t offset, uint32_t value)
{
    REG(drive->base + offset) = value;
}

static bool wait_clear(uint32_t offset, uint32_t bits, uint32_t timeout_ms)
{
    uint32_t start = millis();
    while ((mmc_read(offset) & bits) != 0) {
        if (millis() - start > timeout_ms) {
            return false;
        }
    }
    return true;
}

static bool wait_set(uint32_t offset, uint32_t bits, uint32_t timeout_ms)
{
    uint32_t start = millis();
    while ((mmc_read(offset) & bits) == 0) {
        if (millis() - start > timeout_ms) {
            return false;
        }
    }
    return true;
}

static void cru_masked_bit(uint32_t base, uint32_t id, bool set)
{
    uint32_t bit = id % 16;
    REG(base + 4u * (id / 16)) = (1u << (bit + 16)) | (set ? 1u << bit : 0u);
}

static bool update_clock(void)
{
    mmc_write(MMC_CMD, CMD_START | CMD_CLOCK_ONLY | CMD_WAIT_PREVIOUS);
    return wait_clear(MMC_CMD, CMD_START, COMMAND_TIMEOUT_MS);
}

static void set_fast_clock(void *context, bool fast)
{
    (void)context;
    mmc_write(MMC_CLKENA, 0);
    update_clock();
    REG(CRU_MMC_DIVIDERS) = (fast ? CRU_DIVIDER_TRANSFER : CRU_DIVIDER_IDENTIFY)
                            << (drive == &internal ? INTERNAL_DIVIDER_SHIFT : 0);
    mmc_write(MMC_CLKDIV, fast ? 0 : 1);
    update_clock();
    mmc_write(MMC_CLKENA, CLKENA_ON);
    update_clock();
}

static void set_wide_bus(void *context, bool wide)
{
    (void)context;
    mmc_write(MMC_CTYPE, wide ? CTYPE_4_BIT : 0);
}

static void host_delay(void *context, uint32_t milliseconds)
{
    (void)context;
    delay_ms(milliseconds);
}

static uint32_t command_flags(SdCommand command)
{
    uint32_t flags = command.initialise ? CMD_INITIALISE : 0;
    if (command.response != SD_RESPONSE_NONE) {
        flags |= CMD_RESPONSE;
    }
    if (command.response == SD_RESPONSE_LONG) {
        flags |= CMD_LONG;
    }
    if (command.response != SD_RESPONSE_NONE && command.response != SD_RESPONSE_SHORT_NO_CRC) {
        flags |= CMD_CHECK_CRC;
    }
    return flags;
}

static bool command_ok(uint32_t flags)
{
    uint32_t errors = INT_RESPONSE_ERROR | INT_RESPONSE_TIMEOUT | INT_HARDWARE_LOCKED;
    if ((flags & CMD_CHECK_CRC) != 0) {
        errors |= INT_RESPONSE_CRC;
    }
    return (mmc_read(MMC_RINTSTS) & errors) == 0;
}

static bool issue(uint32_t command, uint32_t argument)
{
    mmc_write(MMC_RINTSTS, INT_ALL);
    mmc_write(MMC_CMDARG, argument);
    mmc_write(MMC_CMD, command);
    return wait_clear(MMC_CMD, CMD_START, COMMAND_TIMEOUT_MS) &&
           wait_set(MMC_RINTSTS, INT_COMMAND_DONE, COMMAND_TIMEOUT_MS);
}

static bool host_command(void *context, SdCommand command, uint32_t response[4])
{
    (void)context;
    if (!wait_clear(MMC_STATUS, STATUS_CARD_BUSY, BUSY_TIMEOUT_MS)) {
        return false;
    }
    uint32_t flags = command_flags(command);
    if (!issue(CMD_BASE | flags | command.index, command.argument) || !command_ok(flags)) {
        return false;
    }
    for (uint32_t index = 0; index < 4; index++) {
        response[index] = mmc_read(MMC_RESP0 + 4u * index);
    }
    return command.response != SD_RESPONSE_SHORT_BUSY ||
           wait_clear(MMC_STATUS, STATUS_CARD_BUSY, BUSY_TIMEOUT_MS);
}

static const SdHost HOST = {host_command, set_fast_clock, set_wide_bus, host_delay, 0};

static void reset_controller(void)
{
    delay_ms(SETTLE_MS);
    mmc_write(MMC_CTRL, CTRL_RESET_ALL);
    wait_clear(MMC_CTRL, CTRL_RESET_ALL, COMMAND_TIMEOUT_MS);
    mmc_write(MMC_FIFOTH, FIFOTH_VALUE);
    mmc_write(MMC_CTYPE, 0);
    mmc_write(MMC_CLKSRC, 0);
    mmc_write(MMC_TMOUT, TMOUT_VALUE);
    mmc_write(MMC_RINTSTS, INT_ALL);
    mmc_write(MMC_INTMASK, 0);
    mmc_write(MMC_PWREN, 1);
    delay_ms(SETTLE_MS);
}

static void power_controller(void)
{
    cru_masked_bit(CRU_GATE_BASE, GATE_SD_BUS, false);
    cru_masked_bit(CRU_GATE_BASE, GATE_SD_CARD_CLOCK, false);
    cru_masked_bit(CRU_RESET_BASE, RESET_SD, false);
    REG(CRU_MMC_DIVIDERS) = CRU_DIVIDER_IDENTIFY;
    for (uint8_t pin = FIRST_DATA_PIN; pin <= LAST_DATA_PIN; pin++) {
        gpio_set_function((Pin){1, pin}, 1);
    }
    reset_controller();
}

static bool card_present(void)
{
    gpio_input(CARD_DETECT);
    gpio_set_pull(CARD_DETECT, true);
    delay_ms(1);
    return !gpio_read(CARD_DETECT);
}

SdStatus sdmmc_start(void)
{
    removable.base = SD_BASE;
    drive = &removable;
    SdStatus status = {card_present(), SD_FAIL_RESET, {false, false, false, 0, 0}};
    if (!status.present) {
        return status;
    }
    power_controller();
    status.failure = sd_identify(&removable.card, &HOST);
    removable.ready = status.failure == SD_OK;
    status.card = removable.card;
    return status;
}

static void store_word(uint8_t *out, uint32_t word)
{
    out[0] = (uint8_t)word;
    out[1] = (uint8_t)(word >> 8);
    out[2] = (uint8_t)(word >> 16);
    out[3] = (uint8_t)(word >> 24);
}

static bool drain_fifo(uint8_t *out, uint32_t words)
{
    uint32_t received = 0;
    uint32_t start = millis();
    while (received < words) {
        if ((mmc_read(MMC_RINTSTS) & INT_DATA_ERRORS) != 0 || millis() - start > DATA_TIMEOUT_MS) {
            return false;
        }
        uint32_t ready = mmc_read(MMC_STATUS) >> STATUS_FIFO_COUNT_SHIFT & STATUS_FIFO_COUNT_MASK;
        if (((uintptr_t)out & 3u) == 0) {
            uint32_t *aligned = (uint32_t *)(void *)out;
            while (ready-- > 0 && received < words) {
                aligned[received++] = mmc_read(MMC_FIFO);
            }
            continue;
        }
        while (ready-- > 0 && received < words) {
            store_word(out + 4u * received++, mmc_read(MMC_FIFO));
        }
    }
    return true;
}

static bool prepare_fifo(void)
{
    if (!wait_clear(MMC_STATUS, STATUS_CARD_BUSY, BUSY_TIMEOUT_MS)) {
        return false;
    }
    if ((mmc_read(MMC_STATUS) & STATUS_FIFO_EMPTY) != 0) {
        return true;
    }
    mmc_write(MMC_CTRL, mmc_read(MMC_CTRL) | CTRL_FIFO_RESET);
    return wait_clear(MMC_CTRL, CTRL_FIFO_RESET, COMMAND_TIMEOUT_MS);
}

static bool read_blocks(uint8_t index, uint32_t address, uint32_t count, uint8_t *out)
{
    if (!prepare_fifo()) {
        return false;
    }
    mmc_write(MMC_BLKSIZ, BLOCK_BYTES);
    mmc_write(MMC_BYTCNT, BLOCK_BYTES * count);
    mmc_write(MMC_RINTSTS, INT_ALL);
    mmc_write(MMC_CMDARG, address);
    mmc_write(MMC_CMD, CMD_BASE | CMD_DATA | CMD_CHECK_CRC | CMD_RESPONSE | index);
    bool ok = wait_clear(MMC_CMD, CMD_START, COMMAND_TIMEOUT_MS) &&
              drain_fifo(out, BLOCK_WORDS * count) &&
              wait_set(MMC_RINTSTS, INT_DATA_OVER | INT_DATA_ERRORS, DATA_TIMEOUT_MS) &&
              (mmc_read(MMC_RINTSTS) & INT_DATA_ERRORS) == 0;
    mmc_write(MMC_RINTSTS, INT_ALL);
    return ok;
}

static bool stop_transmission(void)
{
    uint32_t command = CMD_START | CMD_USE_HOLD | CMD_STOP_ABORT | CMD_RESPONSE | CMD_CHECK_CRC |
                       CMD_STOP_TRANSMISSION;
    bool ok = issue(command, sd_rca_argument(&drive->card)) &&
              command_ok(CMD_CHECK_CRC) &&
              wait_clear(MMC_STATUS, STATUS_CARD_BUSY, BUSY_TIMEOUT_MS);
    mmc_write(MMC_RINTSTS, INT_ALL);
    return ok;
}

bool sdmmc_read(void *context, uint32_t lba, uint32_t count, void *buffer)
{
    (void)context;
    if (!drive->ready || count == 0 || lba >= drive->card.sectors ||
        count > drive->card.sectors - lba) {
        return false;
    }
    uint32_t address = sd_block_address(&drive->card, lba);
    if (count == 1) {
        return read_blocks(CMD_READ_SINGLE, address, 1, buffer);
    }
    bool read = read_blocks(CMD_READ_MULTIPLE, address, count, buffer);
    return stop_transmission() && read;
}

/* The time limit is per pause: a card may stop between the blocks of a long write. */
static bool fill_fifo(const uint8_t *in, uint32_t words)
{
    uint32_t sent = 0;
    uint32_t progress = millis();
    while (sent < words) {
        uint32_t failures = INT_DATA_ERRORS | INT_RESPONSE_ERROR | INT_RESPONSE_TIMEOUT;
        uint32_t now = millis();
        if ((mmc_read(MMC_RINTSTS) & failures) != 0 || now - progress > DATA_TIMEOUT_MS) {
            return false;
        }
        while (sent < words && (mmc_read(MMC_STATUS) & STATUS_FIFO_FULL) == 0) {
            const uint8_t *bytes = in + 4u * sent++;
            mmc_write(MMC_FIFO, (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 |
                                    (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24);
            progress = now;
        }
    }
    return true;
}

static bool wait_for_transfer_state(void)
{
    uint32_t start = millis();
    SdCommand status = {CMD_SEND_STATUS, sd_rca_argument(&drive->card), SD_RESPONSE_SHORT, false};
    while (millis() - start < WRITE_SETTLE_TIMEOUT_MS) {
        uint32_t response[4] = {0, 0, 0, 0};
        if (host_command(0, status, response) && (response[0] & CARD_READY_FOR_DATA) != 0 &&
            ((response[0] >> CARD_STATE_SHIFT) & CARD_STATE_MASK) == CARD_STATE_TRANSFER) {
            return true;
        }
    }
    return false;
}

bool sdmmc_write_sectors(void *context, uint32_t lba, uint32_t count, const void *buffer)
{
    (void)context;
    if (!drive->ready || count == 0 || lba >= drive->card.sectors ||
        count > drive->card.sectors - lba || !prepare_fifo()) {
        return false;
    }
    mmc_write(MMC_BLKSIZ, BLOCK_BYTES);
    mmc_write(MMC_BYTCNT, BLOCK_BYTES * count);
    mmc_write(MMC_RINTSTS, INT_ALL);
    mmc_write(MMC_CMDARG, sd_block_address(&drive->card, lba));
    mmc_write(MMC_CMD, CMD_BASE | CMD_DATA | CMD_WRITE | CMD_CHECK_CRC | CMD_RESPONSE |
                           (count == 1 ? CMD_WRITE_SINGLE : CMD_WRITE_MULTIPLE));
    bool ok = wait_clear(MMC_CMD, CMD_START, COMMAND_TIMEOUT_MS) &&
              fill_fifo(buffer, BLOCK_WORDS * count) &&
              wait_set(MMC_RINTSTS, INT_DATA_OVER | INT_DATA_ERRORS, DATA_TIMEOUT_MS) &&
              (mmc_read(MMC_RINTSTS) & INT_DATA_ERRORS) == 0;
    mmc_write(MMC_RINTSTS, INT_ALL);
    if (count > 1) {
        ok = stop_transmission() && ok;
    }
    return wait_clear(MMC_STATUS, STATUS_CARD_BUSY, BUSY_TIMEOUT_MS) && wait_for_transfer_state() &&
           ok;
}

bool sdmmc_write(void *context, uint32_t lba, const void *buffer)
{
    return sdmmc_write_sectors(context, lba, 1, buffer);
}

static bool mmc_send(uint8_t index, uint32_t argument, SdResponse response, uint32_t words[4])
{
    return host_command(0, (SdCommand){index, argument, response, index == CMD_GO_IDLE}, words);
}

/* Stays on one data line, which needs no change to the chip's own settings. */
static bool mmc_identify(SdCard *card)
{
    uint32_t words[4];
    *card = (SdCard){.rca = MMC_ADDRESS};
    set_wide_bus(0, false);
    set_fast_clock(0, false);
    mmc_send(CMD_GO_IDLE, 0, SD_RESPONSE_NONE, words);
    uint32_t start = millis();
    while (!mmc_send(CMD_MMC_POWER_UP, MMC_OCR_REQUEST, SD_RESPONSE_SHORT_NO_CRC, words) ||
           (words[0] & MMC_OCR_READY) == 0) {
        if (millis() - start > MMC_POWER_UP_MS) {
            return false;
        }
    }
    card->high_capacity = (words[0] & MMC_OCR_SECTORS) != 0;
    uint32_t address = sd_rca_argument(card);
    if (!mmc_send(CMD_ALL_SEND_CID, 0, SD_RESPONSE_LONG, words) ||
        !mmc_send(CMD_MMC_SET_ADDRESS, address, SD_RESPONSE_SHORT, words) ||
        !mmc_send(CMD_SELECT, address, SD_RESPONSE_SHORT_BUSY, words) ||
        !mmc_send(CMD_SET_BLOCK_LENGTH, BLOCK_BYTES, SD_RESPONSE_SHORT, words)) {
        return false;
    }
    set_fast_clock(0, true);
    return true;
}

/* Pins and clocks as Fosi's V137 sets them. It also tries the SD protocol before MMC. */
bool internal_start(void)
{
    cru_masked_bit(CRU_GATE_BASE, GATE_INTERNAL_BUS, false);
    cru_masked_bit(CRU_GATE_BASE, GATE_INTERNAL_CARD_CLOCK, false);
    cru_masked_bit(CRU_RESET_BASE, RESET_INTERNAL, false);
    REG(GRF_INTERNAL_PINS_A) = INTERNAL_PINS_A;
    REG(GRF_INTERNAL_PINS_B) = INTERNAL_PINS_B;
    REG(GRF_INTERNAL_PINS_C) = INTERNAL_PINS_C;
    internal.base = INTERNAL_BASE;
    drive = &internal;
    reset_controller();
    internal.ready = sd_identify(&internal.card, &HOST) == SD_OK || mmc_identify(&internal.card);
    /* Nothing past the two firmware slots can be reached. */
    internal.card.sectors = INTERNAL_FIRMWARE_START + UPDATE_SLOTS * UPDATE_SLOT_SECTORS;
    drive = &removable;
    return internal.ready;
}

bool internal_read(uint32_t sector, uint32_t count, void *buffer)
{
    drive = &internal;
    bool ok = sdmmc_read(0, INTERNAL_FIRMWARE_START + sector, count, buffer);
    drive = &removable;
    return ok;
}

bool internal_write(uint32_t sector, const void *buffer)
{
    drive = &internal;
    bool ok = sdmmc_write(0, INTERNAL_FIRMWARE_START + sector, buffer);
    drive = &removable;
    return ok;
}
