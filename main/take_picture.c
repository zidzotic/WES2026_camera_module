#include "sdkconfig.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/unistd.h>

#include "esp_log.h"
#include "esp_system.h"
#include "esp_err.h"
#include "nvs_flash.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#ifndef portTICK_RATE_MS
#define portTICK_RATE_MS portTICK_PERIOD_MS
#endif

#include "esp_camera.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include "driver/sdmmc_host.h"


#include "wifi_station.h"
#include "mqtt_service.h"

#include "uart_link_slave.h"

#if defined(CONFIG_CAMERA_AF_SUPPORT) && CONFIG_CAMERA_AF_SUPPORT
#include "esp_camera_af.h"
#endif

#define BOARD_ESP32CAM_AITHINKER
#define BOARD_WROVER_KIT 1
#include "camera_pinout.h"

static const char *TAG = "cam_sd";
static int s_image_index = 1;

#if ESP_CAMERA_SUPPORTED
static camera_config_t camera_config = {
    .pin_pwdn = CAM_PIN_PWDN,
    .pin_reset = CAM_PIN_RESET,
    .pin_xclk = CAM_PIN_XCLK,
    .pin_sccb_sda = CAM_PIN_SIOD,
    .pin_sccb_scl = CAM_PIN_SIOC,

    .pin_d7 = CAM_PIN_D7,
    .pin_d6 = CAM_PIN_D6,
    .pin_d5 = CAM_PIN_D5,
    .pin_d4 = CAM_PIN_D4,
    .pin_d3 = CAM_PIN_D3,
    .pin_d2 = CAM_PIN_D2,
    .pin_d1 = CAM_PIN_D1,
    .pin_d0 = CAM_PIN_D0,
    .pin_vsync = CAM_PIN_VSYNC,
    .pin_href = CAM_PIN_HREF,
    .pin_pclk = CAM_PIN_PCLK,

    .xclk_freq_hz = 20000000,
    .ledc_timer = LEDC_TIMER_0,
    .ledc_channel = LEDC_CHANNEL_0,

    .pixel_format = PIXFORMAT_JPEG,
    .frame_size = FRAMESIZE_VGA,
    .jpeg_quality = 12,
    .fb_count = 2,
    .fb_location = CAMERA_FB_IN_PSRAM,
    .grab_mode = CAMERA_GRAB_WHEN_EMPTY,
};
#endif

static esp_err_t init_camera(void)
{
#if ESP_CAMERA_SUPPORTED
    esp_err_t err = esp_camera_init(&camera_config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Camera init failed: %s", esp_err_to_name(err));
        return err;
    }
    return ESP_OK;
#else
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

#if defined(CONFIG_CAMERA_AF_SUPPORT) && CONFIG_CAMERA_AF_SUPPORT
static void maybe_init_autofocus(void)
{
    sensor_t *s = esp_camera_sensor_get();
    if (!s) {
        ESP_LOGW(TAG, "AF: no sensor handle");
        return;
    }

    if (!esp_camera_af_is_supported(s)) {
        ESP_LOGI(TAG, "AF: not supported by this sensor");
        return;
    }

    esp_camera_af_config_t af_cfg = {
        .mode = ESP_CAMERA_AF_MODE_AUTO,
        .timeout_ms = CONFIG_CAMERA_AF_DEFAULT_TIMEOUT_MS,
    };

    esp_err_t ret = esp_camera_af_init(s, &af_cfg);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "AF init failed: %s", esp_err_to_name(ret));
        return;
    }

    ESP_LOGI(TAG, "AF initialized");
}
#endif

static esp_err_t init_sdcard(void)
{
    esp_err_t ret;

    esp_vfs_fat_sdmmc_mount_config_t mount_config = {
        .format_if_mount_failed = false,
        .max_files = 5,
        .allocation_unit_size = 16 * 1024
    };

    sdmmc_card_t *card;
    const char mount_point[] = "/sdcard";

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.flags = SDMMC_HOST_FLAG_1BIT;
    host.max_freq_khz = SDMMC_FREQ_DEFAULT;

    sdmmc_slot_config_t slot_config = SDMMC_SLOT_CONFIG_DEFAULT();
    slot_config.width = 1;
    slot_config.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;

    ESP_LOGI(TAG, "Mounting SD card...");

    ret = esp_vfs_fat_sdmmc_mount(mount_point, &host, &slot_config, &mount_config, &card);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to mount filesystem: %s", esp_err_to_name(ret));
        return ret;
    }

    sdmmc_card_print_info(stdout, card);
    ESP_LOGI(TAG, "SD card mounted at %s", mount_point);

    return ESP_OK;
}

static esp_err_t save_frame_to_sd(camera_fb_t *fb, int index)
{
    if (fb == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    char path[64];
    snprintf(path, sizeof(path), "/sdcard/pic_%04d.jpg", index);

    FILE *f = fopen(path, "wb");
    if (!f) {
        ESP_LOGE(TAG, "Failed to open file for writing: %s", path);
        return ESP_FAIL;
    }

    size_t written = fwrite(fb->buf, 1, fb->len, f);
    fclose(f);

    if (written != fb->len) {
        ESP_LOGE(TAG, "Write failed: %s (written %u / %u)", path, (unsigned)written, (unsigned)fb->len);
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "Saved file: %s (%u bytes)", path, (unsigned)fb->len);
    return ESP_OK;
}


void mqtt_publish_camera_image(const uint8_t *image_data, int image_len)
{
    
    mqtt_send_message("chat/clients/mom_1/image" ,(const char *)image_data, image_len);
    ESP_LOGI(TAG, "Camera image published, msg_id=%d, len=%d", 1, image_len);
}

void mqtt_publish_camera_video(const uint8_t *image_data, int image_len)
{
    
    mqtt_send_message("chat/clients/mom_1/video" ,(const char *)image_data, image_len);
    ESP_LOGI(TAG, "Video image published, msg_id=%d, len=%d", 1, image_len);
}

/* Dummy callbacks zbog postojećeg headera/prototipa */
static size_t my_get_track_count(void)
{
    return 0;
}

static const char *my_get_track_name(size_t index)
{
    (void)index;
    return NULL;
}

static esp_err_t my_play_track(size_t index)
{
    (void)index;
    return ESP_ERR_NOT_SUPPORTED;
}

static esp_err_t my_stop_playback(void)
{
    return ESP_OK;
}

static bool my_is_playing(void)
{
    return false;
}

static uint8_t my_get_current_track(void)
{
    return 0xFF;
}

static bool my_get_sensor_ok(void)
{
    return true;
}

static uint16_t my_get_distance_mm(void)
{
    return 345;
}

static esp_err_t my_trigger_video(void)
{
    //ESP_LOGI(TAG, "Camera trigger requested");
    //ESP_LOGI(TAG, "Taking picture...");

    camera_fb_t *pic = esp_camera_fb_get();
    if (!pic) {
        ESP_LOGE(TAG, "Capture failed");
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "Picture taken! Size: %u bytes", (unsigned)pic->len);
    mqtt_publish_camera_video(pic->buf, pic->len);

    // esp_err_t save_ret = save_frame_to_sd(pic, s_image_index);
    // if (save_ret == ESP_OK) {
    //     s_image_index++;
    // } else {
    //     ESP_LOGE(TAG, "Failed to save image");
    // }

    esp_camera_fb_return(pic);
    return ESP_OK;
}

static esp_err_t my_trigger_camera(void)
{
    //ESP_LOGI(TAG, "Camera trigger requested");
    //ESP_LOGI(TAG, "Taking picture...");

    camera_fb_t *pic = esp_camera_fb_get();
    if (!pic) {
        ESP_LOGE(TAG, "Capture failed");
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "Picture taken! Size: %u bytes", (unsigned)pic->len);
    mqtt_publish_camera_image(pic->buf, pic->len);

    esp_err_t save_ret = save_frame_to_sd(pic, s_image_index);
    if (save_ret == ESP_OK) {
        s_image_index++;
    } else {
        ESP_LOGE(TAG, "Failed to save image");
    }

    esp_camera_fb_return(pic);
    return ESP_OK;
}






void app_main(void)
{

    wifi_station_init();
    mqtt_init();

    esp_err_t ret = nvs_flash_init();
    if (ret != ESP_OK && ret != ESP_ERR_NVS_NO_FREE_PAGES && ret != ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGE(TAG, "nvs_flash_init failed: %s", esp_err_to_name(ret));
        return;
    }

    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }

#if !ESP_CAMERA_SUPPORTED
    ESP_LOGE(TAG, "Camera support is not available for this chip");
    return;
#endif

    ESP_ERROR_CHECK(init_camera());

#if defined(CONFIG_CAMERA_AF_SUPPORT) && CONFIG_CAMERA_AF_SUPPORT
    maybe_init_autofocus();
#endif

    ESP_ERROR_CHECK(init_sdcard());

    uart_link_slave_ops_t ops = {
        .get_track_count = my_get_track_count,
        .get_track_name = my_get_track_name,
        .play_track = my_play_track,
        .stop_playback = my_stop_playback,
        .is_playing = my_is_playing,
        .get_current_track = my_get_current_track,
        .get_sensor_ok = my_get_sensor_ok,
        .get_distance_mm = my_get_distance_mm,
        .trigger_camera = my_trigger_camera,
        .trigger_video = my_trigger_video,
    };
    

    ESP_ERROR_CHECK(uart_link_slave_init(&ops));

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}