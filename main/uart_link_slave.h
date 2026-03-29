#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

typedef struct {
    uint8_t current_track;
    bool is_playing;
    bool sensor_ok;
    bool camera_ok;
    uint16_t distance_mm;
} slave_status_t;

typedef struct
{
    size_t (*get_track_count)(void);
    const char *(*get_track_name)(size_t index);
    esp_err_t (*play_track)(size_t index);
    esp_err_t (*stop_playback)(void);
    bool (*is_playing)(void);
    uint8_t (*get_current_track)(void);
    bool (*get_sensor_ok)(void);
    uint16_t (*get_distance_mm)(void);
    esp_err_t (*trigger_camera)(void);
    esp_err_t (*trigger_video)(void);
} uart_link_slave_ops_t;


esp_err_t uart_link_slave_init(const uart_link_slave_ops_t *ops);