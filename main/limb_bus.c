#include "sdkconfig.h"
#include "runtime.h"
#include "esp_err.h"
#include "esp_log.h"

#if CONFIG_MOBAN_LIMB_BUS
#include "limb_scan.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_random.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static i2c_master_dev_handle_t mux, node;
static i2c_master_bus_handle_t bus;
static limb_scan scan;
static const int enable_pin[MO_SLOT_COUNT] = {
    CONFIG_MOBAN_SLOT_0_EN, CONFIG_MOBAN_SLOT_1_EN, CONFIG_MOBAN_SLOT_2_EN, CONFIG_MOBAN_SLOT_3_EN
};
#ifdef CONFIG_MOBAN_SLOT_EN_LOW
#define SLOT_POWER_ON 0
#else
#define SLOT_POWER_ON 1
#endif
static uint32_t session;
static const int reset_pin = CONFIG_MOBAN_MUX_RESET;

static esp_err_t isolate(void)
{
    esp_err_t err = gpio_set_level(reset_pin, 0);
    if (err != ESP_OK) return err;
    esp_rom_delay_us(10);
    err = gpio_set_level(reset_pin, 1);
    if (err != ESP_OK) return err;
    esp_rom_delay_us(10);
    return ESP_OK;
}

static bool read_node(void *ctx, uint8_t reg, uint8_t *data, size_t n)
{
    bool *ok = ctx;
    *ok = i2c_master_transmit_receive(node, &reg, 1, data, n, 12) == ESP_OK;
    return *ok;
}

static bool write_node(void *ctx, const uint8_t *data, size_t n)
{
    bool *ok = ctx;
    *ok = i2c_master_transmit(node, data, n, 12) == ESP_OK;
    return *ok;
}

static bool select_slot(void *ctx, unsigned slot)
{
    (void)ctx;
    uint8_t channel = (uint8_t)(1u << slot);
    return i2c_master_transmit(mux, &channel, 1, 12) == ESP_OK;
}

static bool recover_mux(void *ctx)
{
    (void)ctx;
    uint8_t mask;
    if (isolate() != ESP_OK || i2c_master_bus_reset(bus) != ESP_OK) return false;
    if (i2c_master_receive(mux, &mask, 1, 12) != ESP_OK || (mask & 0x0f)) return false;
    /* Verify the upstream write path too, without connecting a branch. */
    uint8_t off = 0;
    return i2c_master_transmit(mux, &off, 1, 12) == ESP_OK;
}

static bool poll_node(void *ctx, unsigned slot, limb_reader *reader, limb_poll_result *out)
{
    (void)ctx;
    (void)slot;
    bool ok = true;
    const limb_transport transport = {.ctx=&ok, .read=read_node, .write=write_node};
    if (++session == 0) session++;
    *out = limb_poll(reader, &transport, session);
    return ok;
}

static bool set_slot_power(void *ctx, unsigned slot, bool on)
{
    (void)ctx;
    return enable_pin[slot] >= 0 &&
           gpio_set_level(enable_pin[slot], on ? SLOT_POWER_ON : !SLOT_POWER_ON) == ESP_OK;
}

static void poll_task(void *arg)
{
    (void)arg;
    const limb_scan_io io = {.select=select_slot, .recover=recover_mux, .poll=poll_node,
                             .set_power=set_slot_power};
    for (;;) {
        for (unsigned i=0; i<MO_SLOT_COUNT; ++i) {
            uint64_t now = (uint64_t)esp_timer_get_time()/1000;
            limb_poll_result result;
            enum scan_event event = limb_scan_slot(&scan, &io, i, now, &result);
            if (event == SCAN_BUS_DOWN) device_bus_fault();
            if (event != SCAN_OBSERVED) continue;
            device_observe(i, &result);
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

static bool valid_output(int pin)
{
    return pin >= 0 && pin < GPIO_NUM_MAX && GPIO_IS_VALID_OUTPUT_GPIO(pin);
}

mo_driver_diagnostic limb_bus_start(void)
{
    int sda = CONFIG_MOBAN_SDA, scl = CONFIG_MOBAN_SCL;
    if (sda == -1 && scl == -1 && reset_pin == -1) {
        for (unsigned i = 0; i < MO_SLOT_COUNT; ++i)
            if (enable_pin[i] != -1) return (mo_driver_diagnostic){MO_HW_PINS, ESP_ERR_INVALID_ARG};
        return (mo_driver_diagnostic){MO_HW_UNCONFIGURED, 0};
    }
    if (!valid_output(sda) || !valid_output(scl) || !valid_output(reset_pin) ||
        sda == scl || sda == reset_pin || scl == reset_pin) return (mo_driver_diagnostic){MO_HW_PINS, ESP_ERR_INVALID_ARG};
    for (unsigned i=0; i<MO_SLOT_COUNT; i++) {
        int pin = enable_pin[i];
        if (pin == -1) continue;
        if (!valid_output(pin) || pin==sda || pin==scl || pin==reset_pin) return (mo_driver_diagnostic){MO_HW_PINS, ESP_ERR_INVALID_ARG};
        for (unsigned j=0;j<i;j++) if (enable_pin[j]==pin) return (mo_driver_diagnostic){MO_HW_PINS, ESP_ERR_INVALID_ARG};
    }
    esp_err_t err = gpio_set_direction(reset_pin, GPIO_MODE_OUTPUT);
    if (err == ESP_OK) err = isolate();
    if (err != ESP_OK) return (mo_driver_diagnostic){MO_HW_RESET, err};
    i2c_master_bus_config_t cfg = {.i2c_port=-1, .sda_io_num=sda, .scl_io_num=scl,
        .clk_source=I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt=7};
    err = i2c_new_master_bus(&cfg, &bus);
    if (err != ESP_OK) return (mo_driver_diagnostic){MO_HW_I2C, err};
    enum mo_driver_stage stage = MO_HW_MUX;
    i2c_device_config_t dev = {.dev_addr_length=I2C_ADDR_BIT_LEN_7,
        .device_address=CONFIG_MOBAN_MUX_ADDRESS, .scl_speed_hz=100000};
    err = i2c_master_bus_add_device(bus, &dev, &mux);
    if (err != ESP_OK) goto cleanup;
    stage = MO_HW_NODE;
    dev.device_address = LIMB_ADDRESS;
    err = i2c_master_bus_add_device(bus, &dev, &node);
    if (err != ESP_OK) goto cleanup;
    stage = MO_HW_POWER;
    for (unsigned i=0; i<MO_SLOT_COUNT; i++) {
        if (enable_pin[i] < 0) continue;
        err = gpio_set_level(enable_pin[i], !SLOT_POWER_ON);
        if (err != ESP_OK) goto cleanup;
        err = gpio_set_direction(enable_pin[i], GPIO_MODE_OUTPUT);
        if (err != ESP_OK) goto cleanup;
        limb_scan_powered_off(&scan, i, (uint64_t)esp_timer_get_time()/1000 + 100);
    }
    session = esp_random();
    if (xTaskCreate(poll_task, "limb_bus", 4096, NULL, 5, NULL) == pdPASS)
        return (mo_driver_diagnostic){MO_HW_READY, 0};
    stage = MO_HW_TASK;
    err = ESP_ERR_NO_MEM;
cleanup:
    if (node) i2c_master_bus_rm_device(node);
    if (mux) i2c_master_bus_rm_device(mux);
    i2c_del_master_bus(bus);
    node = NULL;
    mux = NULL;
    return (mo_driver_diagnostic){stage, err};
}
#else
mo_driver_diagnostic limb_bus_start(void)
{
    ESP_LOGI("limb_bus", "Wiring not configured; slots remain offline");
    return (mo_driver_diagnostic){MO_HW_DISABLED, 0};
}
#endif
