// #ifndef MQTT_SERVICE_H
// #define MQTT_SERVICE_H

// #include <stdint.h>

// void mqtt_init(void);
// void mqtt_send_message(char* topic ,uint8_t* message, int len);

// #endif
#ifndef MQTT_SERVICE_H
#define MQTT_SERVICE_H

#include <stdint.h>
#include <stdbool.h>

void mqtt_init(void);
void mqtt_send_message(char* topic, uint8_t* message, int len);
bool mqtt_get_latest_message(char *sender_out, int sender_out_len, char *text_out, int text_out_len);
void mqtt_publish_child_chat_message(const char *text);

#endif