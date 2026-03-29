#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define LINK_SOF1 0xA5
#define LINK_SOF2 0x5A

#define LINK_MAX_PAYLOAD 256
#define LINK_FRAME_OVERHEAD 9
#define LINK_MAX_FRAME_SIZE (LINK_FRAME_OVERHEAD + LINK_MAX_PAYLOAD)

typedef enum {
    LINK_PKT_TYPE_REQ = 0x01,
    LINK_PKT_TYPE_RESP = 0x02,
} link_pkt_type_t;

typedef enum {
    LINK_CMD_PING = 0x01,
    LINK_CMD_GET_STATUS = 0x02,
    LINK_CMD_GET_TRACK_LIST = 0x03,
    LINK_CMD_PLAY_TRACK = 0x04,
    LINK_CMD_STOP_PLAYBACK = 0x05,
    LINK_CMD_GET_SENSOR_STATE = 0x06,
    LINK_CMD_TRIGGER_CAMERA = 0x07,
    LINK_CMD_TRIGGER_VIDEO = 0x08,
} link_cmd_t;

typedef enum {
    LINK_RESP_OK = 0x00,
    LINK_RESP_ERR_UNKNOWN_CMD = 0x01,
    LINK_RESP_ERR_BAD_PAYLOAD = 0x02,
    LINK_RESP_ERR_BAD_INDEX = 0x03,
    LINK_RESP_ERR_BUSY = 0x04,
    LINK_RESP_ERR_INTERNAL = 0x05,
    LINK_RESP_ERR_CRC = 0x06,
    LINK_RESP_ERR_TIMEOUT = 0x07,
} link_resp_code_t;

typedef struct __attribute__((packed)) {
    uint8_t sof1;
    uint8_t sof2;
    uint8_t type;
    uint8_t cmd;
    uint8_t seq;
    uint16_t len;
} link_header_t;

typedef struct {
    uint8_t type;
    uint8_t cmd;
    uint8_t seq;
    uint16_t len;
    uint8_t payload[LINK_MAX_PAYLOAD];
} link_packet_t;

/* generički response payload */
typedef struct __attribute__((packed)) {
    uint8_t status;
} link_resp_base_t;

/* GET_STATUS response */
typedef struct __attribute__((packed)) {
    uint8_t status;
    uint8_t is_playing;
    uint8_t current_track;
    uint8_t sensor_ok;
    uint8_t camera_ok;
    uint16_t distance_mm;
} link_resp_status_t;

/* PLAY_TRACK request */
typedef struct __attribute__((packed)) {
    uint8_t track_index;
} link_req_play_track_t;

/* PLAY_TRACK response */
typedef struct __attribute__((packed)) {
    uint8_t status;
    uint8_t current_track;
} link_resp_play_track_t;

/* GET_SENSOR_STATE response */
typedef struct __attribute__((packed)) {
    uint8_t status;
    uint8_t valid;
    uint16_t distance_mm;
} link_resp_sensor_t;

/* helper za listu pjesama:
   payload format:
   [status:1][count:1][len:1][name bytes...][len:1][name bytes...]...
*/
#define LINK_TRACK_NAME_MAX_LEN 32
#define LINK_TRACK_MAX_COUNT 16