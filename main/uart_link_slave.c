#include "uart_link_slave.h"

#include <string.h>
#include <stdio.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "driver/uart.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_check.h"

#include "link_protocol.h"
#include "link_crc.h"

static const char *TAG = "uart_link_slave";

/* ESP32-CAM receive-only */
#define SLAVE_UART_NUM          UART_NUM_2
#define SLAVE_UART_RX_GPIO      GPIO_NUM_3
#define SLAVE_UART_BAUDRATE     115200
#define SLAVE_UART_RX_BUF_SIZE  1024
#define SLAVE_UART_TASK_STACK   4096
#define SLAVE_UART_TASK_PRIO    8

static TaskHandle_t s_slave_rx_task = NULL;
static uart_link_slave_ops_t s_ops;

static uint16_t rd_le16(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static bool uart_link_slave_parse_frame(const uint8_t *frame, size_t frame_len, link_packet_t *out_pkt)
{
    if (frame_len < LINK_FRAME_OVERHEAD) {
        return false;
    }

    if (frame[0] != LINK_SOF1 || frame[1] != LINK_SOF2) {
        return false;
    }

    uint16_t len = rd_le16(&frame[5]);
    if (len > LINK_MAX_PAYLOAD) {
        return false;
    }

    if (frame_len != (size_t)(7 + len + 2)) {
        return false;
    }

    uint16_t crc_rx = rd_le16(&frame[7 + len]);
    uint16_t crc_calc = link_crc16_ccitt(frame, 7 + len);
    if (crc_rx != crc_calc) {
        return false;
    }

    out_pkt->type = frame[2];
    out_pkt->cmd = frame[3];
    out_pkt->seq = frame[4];
    out_pkt->len = len;

    if (len > 0) {
        memcpy(out_pkt->payload, &frame[7], len);
    }

    return true;
}

static void slave_dispatch_request(const link_packet_t *req)
{
    if (req->type != LINK_PKT_TYPE_REQ) {
        return;
    }

    
    switch (req->cmd) {
        case LINK_CMD_TRIGGER_CAMERA:
            if (s_ops.trigger_camera) {
                esp_err_t err = s_ops.trigger_camera();
                if (err != ESP_OK) {
                    ESP_LOGW(TAG, "trigger_camera failed: %s", esp_err_to_name(err));
                }
            }
            break;

        case LINK_CMD_TRIGGER_VIDEO:
            if (s_ops.trigger_video) {
                esp_err_t err = s_ops.trigger_video();
                if (err != ESP_OK) {
                    ESP_LOGW(TAG, "trigger_video failed: %s", esp_err_to_name(err));
                }
            }
            break;

        default:
            ESP_LOGI(TAG, "Ignoring unsupported cmd: 0x%02X", req->cmd);
            break;
        }
}

static void uart_link_slave_rx_task_fn(void *arg)
{
    (void)arg;

    uint8_t b = 0;
    uint8_t frame[LINK_MAX_FRAME_SIZE];
    size_t pos = 0;
    size_t expected_len = 0;

    while (1) {
        int n = uart_read_bytes(SLAVE_UART_NUM, &b, 1, pdMS_TO_TICKS(100));
        if (n <= 0) {
            continue;
        }

        if (pos == 0) {
            if (b != LINK_SOF1) {
                continue;
            }
            frame[pos++] = b;
            continue;
        }

        if (pos == 1) {
            if (b != LINK_SOF2) {
                pos = 0;
                continue;
            }
            frame[pos++] = b;
            continue;
        }

        frame[pos++] = b;

        if (pos == 7) {
            uint16_t payload_len = rd_le16(&frame[5]);
            if (payload_len > LINK_MAX_PAYLOAD) {
                pos = 0;
                expected_len = 0;
                continue;
            }
            expected_len = 7 + payload_len + 2;
        }

        if (expected_len > 0 && pos == expected_len) {
            link_packet_t pkt;
            if (uart_link_slave_parse_frame(frame, expected_len, &pkt)) {
                slave_dispatch_request(&pkt);
            } else {
                ESP_LOGW(TAG, "Bad frame");
            }

            pos = 0;
            expected_len = 0;
        }

        if (pos >= sizeof(frame)) {
            pos = 0;
            expected_len = 0;
        }
    }
}

esp_err_t uart_link_slave_init(const uart_link_slave_ops_t *ops)
{
    if (ops == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    memset(&s_ops, 0, sizeof(s_ops));
    s_ops = *ops;

    uart_config_t cfg = {
        .baud_rate = SLAVE_UART_BAUDRATE,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    ESP_RETURN_ON_ERROR(uart_driver_install(SLAVE_UART_NUM, SLAVE_UART_RX_BUF_SIZE, 0, 0, NULL, 0), TAG, "uart_driver_install failed");
    ESP_RETURN_ON_ERROR(uart_param_config(SLAVE_UART_NUM, &cfg), TAG, "uart_param_config failed");

    /* RX only, TX se ne koristi */
    ESP_RETURN_ON_ERROR(uart_set_pin(SLAVE_UART_NUM, UART_PIN_NO_CHANGE, SLAVE_UART_RX_GPIO, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE), TAG, "uart_set_pin failed");

    BaseType_t ok = xTaskCreate(uart_link_slave_rx_task_fn, "uart_slave_rx", SLAVE_UART_TASK_STACK, NULL, SLAVE_UART_TASK_PRIO, &s_slave_rx_task);
    if (ok != pdPASS) {
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "Slave UART initialized in RX-only mode, RX=%d baud=%d", SLAVE_UART_RX_GPIO, SLAVE_UART_BAUDRATE);
    return ESP_OK;
}