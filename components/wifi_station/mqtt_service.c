#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "esp_wifi.h"
#include "esp_system.h"
#include "nvs_flash.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "mqtt_client.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "freertos/queue.h"
#include "freertos/event_groups.h"

#include "lwip/sockets.h"
#include "lwip/dns.h"
#include "lwip/netdb.h"
#include <stdatomic.h>

#include "esp_log.h"

#include "wifi_station.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stdlib.h>
#include "cJSON.h"




static const char *TAG = "mqtt_service";

#define SERVER_MQTT_TLS "mqtts://172.16.55.13:8883"
//#define SERVER_MQTT "mqtt://192.168.1.136:1883"
#define SERVER_MQTT "mqtt://172.16.55.133:1883"


// #define MQTT_CHILD_ID            "child_1"
// #define MQTT_TOPIC_CHILD_INBOX   "chat/clients/child_1/inbox"
// #define MQTT_TOPIC_CHILD_STATUS  "chat/clients/child_1/status"

// #define MQTT_PARENT_ID           "mom_1"

#define MQTT_CHILD_ID                 "child_1"
#define MQTT_PARENT_ID                "mom_1"

#define MQTT_TOPIC_CHILD_INBOX        "chat/clients/child_1/inbox"
#define MQTT_TOPIC_CHILD_STATUS       "chat/clients/child_1/status"

#define MQTT_TOPIC_CHILD_LOCATION_REQ   "chat/clients/child_1/location/request"
#define MQTT_TOPIC_PARENT_LOCATION_RESP "chat/clients/mom_1/location/response"
#define MQTT_TOPIC_PARENT_INBOX  "chat/clients/mom_1/inbox"
#define MQTT_CHILD_SENDER_NAME   "ESP"

/*
extern const uint8_t ca_crt_start[] asm("_binary_ca_crt_start");
extern const uint8_t ca_crt_end[]   asm("_binary_ca_crt_end");

extern const uint8_t esp01_crt_start[] asm("_binary_esp01_crt_start");
extern const uint8_t esp01_crt_end[]   asm("_binary_esp01_crt_end");

extern const uint8_t esp01_key_start[] asm("_binary_esp01_key_start");
extern const uint8_t esp01_key_end[]   asm("_binary_esp01_key_end");
*/

esp_mqtt_client_handle_t client = NULL;

volatile bool x = false;

static char s_latest_sender[64] = {0};
static char s_latest_text[160] = {0};
static volatile bool s_has_new_message = false;
static SemaphoreHandle_t s_message_mutex = NULL;


static void mqtt_subscribe_location_topics(void);
static void mqtt_handle_location_request(const char *json_payload);
static void mqtt_publish_wifi_scan_result(const char *request_id);

static void mqtt_subscribe_location_topics(void)
{
    if (client == NULL) {
        ESP_LOGW(TAG, "mqtt_subscribe_location_topics: client is NULL");
        return;
    }

    int msg_id = esp_mqtt_client_subscribe(client, MQTT_TOPIC_CHILD_LOCATION_REQ, 1);
    ESP_LOGI(TAG, "Subscribed to location request, msg_id=%d, topic=%s", msg_id, MQTT_TOPIC_CHILD_LOCATION_REQ);
}

static void mqtt_handle_child_inbox_message(const char *json_payload)
{
    if (json_payload == NULL) {
        ESP_LOGW(TAG, "Received NULL payload");
        return;
    }

    cJSON *root = cJSON_Parse(json_payload);
    if (root == NULL) {
        ESP_LOGE(TAG, "Failed to parse JSON payload");
        ESP_LOGI(TAG, "RAW PAYLOAD: %s", json_payload);
        return;
    }

    cJSON *typeItem       = cJSON_GetObjectItemCaseSensitive(root, "type");
    cJSON *fromItem       = cJSON_GetObjectItemCaseSensitive(root, "from");
    cJSON *toItem         = cJSON_GetObjectItemCaseSensitive(root, "to");
    cJSON *chatIdItem     = cJSON_GetObjectItemCaseSensitive(root, "chatId");
    cJSON *senderNameItem = cJSON_GetObjectItemCaseSensitive(root, "senderName");
    cJSON *messageIdItem  = cJSON_GetObjectItemCaseSensitive(root, "messageId");
    cJSON *timestampItem  = cJSON_GetObjectItemCaseSensitive(root, "timestamp");
    cJSON *textItem       = cJSON_GetObjectItemCaseSensitive(root, "text");

    const char *type       = cJSON_IsString(typeItem)       ? typeItem->valuestring       : "";
    const char *from       = cJSON_IsString(fromItem)       ? fromItem->valuestring       : "";
    const char *to         = cJSON_IsString(toItem)         ? toItem->valuestring         : "";
    const char *chatId     = cJSON_IsString(chatIdItem)     ? chatIdItem->valuestring     : "";
    const char *senderName = cJSON_IsString(senderNameItem) ? senderNameItem->valuestring : "";
    const char *messageId  = cJSON_IsString(messageIdItem)  ? messageIdItem->valuestring  : "";
    const char *text       = cJSON_IsString(textItem)       ? textItem->valuestring       : "";
    int timestamp          = cJSON_IsNumber(timestampItem)  ? timestampItem->valueint      : 0;

    ESP_LOGI(TAG, "----------------------------------------");
    ESP_LOGI(TAG, "CHILD MESSAGE RECEIVED");
    ESP_LOGI(TAG, "type      : %s", type);
    ESP_LOGI(TAG, "from      : %s", from);
    ESP_LOGI(TAG, "to        : %s", to);
    ESP_LOGI(TAG, "chatId    : %s", chatId);
    ESP_LOGI(TAG, "senderName: %s", senderName);
    ESP_LOGI(TAG, "messageId : %s", messageId);
    ESP_LOGI(TAG, "timestamp : %d", timestamp);
    ESP_LOGI(TAG, "text      : %s", text);
    ESP_LOGI(TAG, "----------------------------------------");

    printf("\n=== MESSAGE FOR CHILD ===\n");
    printf("From : %s (%s)\n", senderName, from);
    printf("Text : %s\n", text);
    printf("=========================\n\n");
    //send message
    //gui_add_message(senderName[0] != '\0' ? senderName : from, text);
    if (s_message_mutex != NULL)
    {
        if (pdTRUE == xSemaphoreTake(s_message_mutex, portMAX_DELAY))
        {
            snprintf(s_latest_sender, sizeof(s_latest_sender), "%s",
                     senderName[0] != '\0' ? senderName : from);
            snprintf(s_latest_text, sizeof(s_latest_text), "%s", text);
            s_has_new_message = true;
            xSemaphoreGive(s_message_mutex);
        }
    }

    cJSON_Delete(root);
}

void mqtt_subscribe_child_topics(void)
{
    if (client == NULL) {
        ESP_LOGW(TAG, "mqtt_subscribe_child_topics: client is NULL");
        return;
    }

    int msg_id = esp_mqtt_client_subscribe(client, MQTT_TOPIC_CHILD_INBOX, 1);
    ESP_LOGI(TAG, "Subscribed to child inbox, msg_id=%d, topic=%s", msg_id, MQTT_TOPIC_CHILD_INBOX);
}

void mqtt_publish_child_status_online(void)
{
    if (client == NULL) {
        ESP_LOGW(TAG, "mqtt_publish_child_status_online: client is NULL");
        return;
    }

    char payload[128];
    int timestamp = (int)(esp_log_timestamp() / 1000);

    snprintf(payload, sizeof(payload),
             "{\"type\":\"status\",\"clientId\":\"%s\",\"status\":\"online\",\"timestamp\":%d}",
             MQTT_CHILD_ID,
             timestamp);

    int msg_id = esp_mqtt_client_publish(client, MQTT_TOPIC_CHILD_STATUS, payload, 0, 1, 1);
    ESP_LOGI(TAG, "Published child online status, msg_id=%d", msg_id);
}

/*
 * @brief Event handler registered to receive MQTT events
 *
 *  This function is called by the MQTT client event loop.
 *
 * @param handler_args user data registered to the event.
 * @param base Event base for the handler(always MQTT Base in this example).
 * @param event_id The id for the received event.
 * @param event_data The data for the event, esp_mqtt_event_handle_t.
 */
static void mqtt_event_handler(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data)
{
    ESP_LOGD(TAG, "Event dispatched from event loop base=%s, event_id=%" PRIi32 "", base, event_id);
    esp_mqtt_event_handle_t event = event_data;
    esp_mqtt_client_handle_t client = event->client;
    int msg_id;
    switch ((esp_mqtt_event_id_t)event_id) {
    // case MQTT_EVENT_CONNECTED:
    //     ESP_LOGI(TAG, "MQTT_EVENT_CONNECTED");
    //     x=true;
    //     //msg_id = esp_mqtt_client_publish(client, "/topic/qos1", "data_3", 0, 1, 0);
    //     //ESP_LOGI(TAG, "sent publish successful, msg_id=%d", msg_id);

    //     msg_id = esp_mqtt_client_subscribe(client, "scada/#", 0);
    //     ESP_LOGI(TAG, "sent subscribe successful, msg_id=%d", msg_id);
    //     break;
    case MQTT_EVENT_CONNECTED:
        ESP_LOGI(TAG, "MQTT_EVENT_CONNECTED");
        x = true;

        msg_id = esp_mqtt_client_subscribe(client, "scada/#", 0);
        ESP_LOGI(TAG, "sent subscribe successful, msg_id=%d", msg_id);

        mqtt_subscribe_child_topics();
        mqtt_subscribe_location_topics();
        mqtt_publish_child_status_online();
        break;
    case MQTT_EVENT_DISCONNECTED:
        ESP_LOGI(TAG, "MQTT_EVENT_DISCONNECTED");
        break;

    case MQTT_EVENT_SUBSCRIBED:
        ESP_LOGI(TAG, "MQTT_EVENT_SUBSCRIBED, msg_id=%d", event->msg_id);
        break;
    case MQTT_EVENT_UNSUBSCRIBED:
        ESP_LOGI(TAG, "MQTT_EVENT_UNSUBSCRIBED, msg_id=%d", event->msg_id);
        break;
    case MQTT_EVENT_PUBLISHED:
        ESP_LOGI(TAG, "MQTT_EVENT_PUBLISHED, msg_id=%d", event->msg_id);
        break;
    // case MQTT_EVENT_DATA:
    //     ESP_LOGI(TAG, "MQTT_EVENT_DATA");
    //     printf("TOPIC=%.*s\r\n", event->topic_len, event->topic);
    //     printf("DATA=%.*s\r\n", event->data_len, event->data);
    //     break;
    case MQTT_EVENT_DATA:
    {
        ESP_LOGI(TAG, "MQTT_EVENT_DATA");

        char *topic = calloc(event->topic_len + 1, sizeof(char));
        char *data  = calloc(event->data_len + 1, sizeof(char));

        if (topic == NULL || data == NULL) {
            ESP_LOGE(TAG, "Memory allocation failed");
            free(topic);
            free(data);
            break;
        }

        memcpy(topic, event->topic, event->topic_len);
        memcpy(data, event->data, event->data_len);

        topic[event->topic_len] = '\0';
        data[event->data_len] = '\0';

        printf("TOPIC=%s\r\n", topic);
        printf("DATA=%s\r\n", data);

        if (strcmp(topic, MQTT_TOPIC_CHILD_INBOX) == 0) {
            mqtt_handle_child_inbox_message(data);
        } else if (strcmp(topic, MQTT_TOPIC_CHILD_LOCATION_REQ) == 0) {
            mqtt_handle_location_request(data);
        }

        free(topic);
        free(data);
        break;
    }
    case MQTT_EVENT_ERROR:
        ESP_LOGI(TAG, "MQTT_EVENT_ERROR");
        break;
    default:
        ESP_LOGI(TAG, "Other event id:%d", event->event_id);
        break;
    }
}

/*
static void mqtt_app_init_tls(void)
{
    esp_mqtt_client_config_t mqtt_cfg = {
        .broker.address.uri = SERVER_MQTT_TLS,
        .broker.verification.certificate = (const char *)ca_crt_start,
        .credentials = {
            .authentication = {
                .certificate = (const char *)esp01_crt_start,
                .key = (const char *)esp01_key_start,
            },
        },
        .network.disable_auto_reconnect = false,
        .network.reconnect_timeout_ms = 2000,
        .buffer.size = 4096,
        .outbox.limit = 14 * 1024, 
    };

    client = esp_mqtt_client_init(&mqtt_cfg);
    esp_mqtt_client_register_event(client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);   
}
*/

static void mqtt_app_init(void)
{
    esp_mqtt_client_config_t mqtt_cfg = {
        .broker.address.uri = SERVER_MQTT,
        .network.disable_auto_reconnect = false,
        .network.reconnect_timeout_ms = 2000,
        .buffer.size = 16384,
        .outbox.limit = 32 * 1024,
    };

    client = esp_mqtt_client_init(&mqtt_cfg);
    esp_mqtt_client_register_event(client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);
}

static void mqtt_app_start(void)
{
    ESP_LOGI(TAG, "Stariting mqtt client...");
    esp_mqtt_client_start(client);
}

static void mqtt_app_stop(void)
{
    if (client == NULL)
    {
        return;
    }
    esp_mqtt_client_stop(client);
    esp_mqtt_client_destroy(client);

    client = NULL;
}


static void mqtt_task(void *arg)
{
    EventGroupHandle_t net_events = network_get_event_group();

    while (1)
    {
        xEventGroupWaitBits(
            net_events,
            NETWORK_CONNECTED_BIT,
            pdFALSE,
            pdTRUE,
            portMAX_DELAY);

        mqtt_app_start();

        while (xEventGroupGetBits(net_events) & NETWORK_CONNECTED_BIT)
        {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }

        mqtt_app_stop();
    }
}

// void mqtt_init(void)
// {
//     mqtt_app_init();
//     xTaskCreate(mqtt_task, "mqtt_task", 4096, NULL, 5, NULL);
// }
void mqtt_init(void)
{
    mqtt_app_init();
    s_message_mutex = xSemaphoreCreateMutex();
    xTaskCreate(mqtt_task, "mqtt_task", 4096, NULL, 5, NULL);
}

void mqtt_send_message(char* topic ,uint8_t* message, int len)
{    
    esp_mqtt_client_publish(client, (const char*)topic, (const char*)message, len, 0,0);
}


bool mqtt_get_latest_message(char *sender_out, int sender_out_len, char *text_out, int text_out_len)
{
    bool has_message = false;

    if ((sender_out == NULL) || (text_out == NULL) || (sender_out_len <= 0) || (text_out_len <= 0))
    {
        return false;
    }

    if (s_message_mutex == NULL)
    {
        return false;
    }

    if (pdTRUE == xSemaphoreTake(s_message_mutex, portMAX_DELAY))
    {
        if (s_has_new_message)
        {
            snprintf(sender_out, sender_out_len, "%s", s_latest_sender);
            snprintf(text_out, text_out_len, "%s", s_latest_text);
            s_has_new_message = false;
            has_message = true;
        }

        xSemaphoreGive(s_message_mutex);
    }

    return has_message;
}


void mqtt_publish_child_chat_message(const char *text)
{
    if ((client == NULL) || (text == NULL) || (text[0] == '\0'))
    {
        return;
    }

    cJSON *root = cJSON_CreateObject();
    if (root == NULL)
    {
        return;
    }

    char message_id[32];
    snprintf(message_id, sizeof(message_id), "esp_%lu", (unsigned long)esp_log_timestamp());

    cJSON_AddStringToObject(root, "type", "message");
    cJSON_AddStringToObject(root, "from", MQTT_CHILD_ID);
    cJSON_AddStringToObject(root, "to", MQTT_PARENT_ID);
    cJSON_AddStringToObject(root, "chatId", "mom_1-child_1");
    cJSON_AddStringToObject(root, "senderName", MQTT_CHILD_SENDER_NAME);
    cJSON_AddStringToObject(root, "messageId", message_id);
    cJSON_AddNumberToObject(root, "timestamp", (int)(esp_log_timestamp() / 1000));
    cJSON_AddStringToObject(root, "text", text);

    char *payload = cJSON_PrintUnformatted(root);
    if (payload != NULL)
    {
        esp_mqtt_client_publish(client, MQTT_TOPIC_PARENT_INBOX, payload, 0, 1, 0);
        free(payload);
    }

    cJSON_Delete(root);
}


static void mqtt_handle_location_request(const char *json_payload)
{
    char request_id[64] = {0};

    if (json_payload != NULL) {
        cJSON *root = cJSON_Parse(json_payload);
        if (root != NULL) {
            cJSON *reqIdItem = cJSON_GetObjectItemCaseSensitive(root, "requestId");
            if (cJSON_IsString(reqIdItem) && (reqIdItem->valuestring != NULL)) {
                snprintf(request_id, sizeof(request_id), "%s", reqIdItem->valuestring);
            }
            cJSON_Delete(root);
        }
    }

    if (request_id[0] == '\0') {
        snprintf(request_id, sizeof(request_id), "req_%lu", (unsigned long)esp_log_timestamp());
    }

    mqtt_publish_wifi_scan_result(request_id);
}

static void mqtt_publish_wifi_scan_result(const char *request_id)
{
    if (client == NULL) {
        ESP_LOGW(TAG, "mqtt_publish_wifi_scan_result: client is NULL");
        return;
    }

    wifi_scan_config_t scan_config = {
        .ssid = NULL,
        .bssid = NULL,
        .channel = 0,
        .show_hidden = true
    };

    esp_err_t err = esp_wifi_scan_start(&scan_config, true);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_scan_start failed: %s", esp_err_to_name(err));
        return;
    }

    uint16_t ap_count = 0;
    err = esp_wifi_scan_get_ap_num(&ap_count);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_scan_get_ap_num failed: %s", esp_err_to_name(err));
        return;
    }

    if (ap_count > 20) {
        ap_count = 20;
    }

    wifi_ap_record_t *ap_records = calloc(ap_count, sizeof(wifi_ap_record_t));
    if (ap_records == NULL) {
        ESP_LOGE(TAG, "Failed to allocate memory for AP records");
        return;
    }

    uint16_t ap_records_count = ap_count;
    err = esp_wifi_scan_get_ap_records(&ap_records_count, ap_records);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_scan_get_ap_records failed: %s", esp_err_to_name(err));
        free(ap_records);
        return;
    }

    cJSON *root = cJSON_CreateObject();
    cJSON *aps = cJSON_CreateArray();

    if ((root == NULL) || (aps == NULL)) {
        ESP_LOGE(TAG, "Failed to create JSON");
        cJSON_Delete(root);
        free(ap_records);
        return;
    }

    cJSON_AddStringToObject(root, "type", "location_scan_result");
    cJSON_AddStringToObject(root, "from", MQTT_CHILD_ID);
    cJSON_AddStringToObject(root, "to", MQTT_PARENT_ID);
    cJSON_AddStringToObject(root, "requestId", request_id != NULL ? request_id : "");
    cJSON_AddNumberToObject(root, "timestamp", (int)(esp_log_timestamp() / 1000));
    cJSON_AddNumberToObject(root, "apCount", ap_records_count);
    cJSON_AddItemToObject(root, "aps", aps);

    for (int i = 0; i < ap_records_count; i++) {
        char bssid_str[18];

        snprintf(bssid_str, sizeof(bssid_str),
                 "%02X:%02X:%02X:%02X:%02X:%02X",
                 ap_records[i].bssid[0], ap_records[i].bssid[1], ap_records[i].bssid[2],
                 ap_records[i].bssid[3], ap_records[i].bssid[4], ap_records[i].bssid[5]);

        cJSON *ap = cJSON_CreateObject();
        if (ap == NULL) {
            continue;
        }

        cJSON_AddStringToObject(ap, "bssid", bssid_str);
        cJSON_AddStringToObject(ap, "ssid", (const char *)ap_records[i].ssid);
        cJSON_AddNumberToObject(ap, "rssi", ap_records[i].rssi);
        cJSON_AddNumberToObject(ap, "channel", ap_records[i].primary);
        cJSON_AddNumberToObject(ap, "authmode", ap_records[i].authmode);

        cJSON_AddItemToArray(aps, ap);
    }

    char *payload = cJSON_PrintUnformatted(root);
    if (payload != NULL) {
        int msg_id = esp_mqtt_client_publish(
            client,
            MQTT_TOPIC_PARENT_LOCATION_RESP,
            payload,
            0,
            1,
            0
        );
        ESP_LOGI(TAG, "Published wifi scan result, msg_id=%d", msg_id);
        free(payload);
    }

    cJSON_Delete(root);
    free(ap_records);
}