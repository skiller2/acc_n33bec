#include "esp_http_server.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include "esp_log.h"
#include "config.h"
#include "wifi.h"
#include "protocol_examples_common.h"
#include "cJSON.h"
#include "wiegand_local.h"
#include "beep.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_littlefs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "esp_efuse.h"
#include "esp_chip_info.h"
#include "esp_mac.h"
#include "esp_flash.h"
#include "esp_app_desc.h"
#include <driver/gpio.h>
#include "ws.h"
#include "rtc.h"
#include "time_sync.h"
#include "barrier.h"
#include "motor.h"
#include "card_store.h"
#include "nvs.h"

#ifndef PROJECT_VERSION
#define PROJECT_VERSION "dev"
#endif

// extern char *log_read_all_json(void);
extern esp_err_t log_read_all_json(httpd_req_t *req);
extern void dispatch_log_event(uint8_t event_id, int port_id, uint64_t value, int64_t ts);
extern void fs_format(void);

static const char *TAG = "http";

static QueueHandle_t event_queue = NULL;


static char response_buffer[512];
static int response_len = 0;
static int parsed_rele1 = 0;
static int parsed_rele2 = 0;
static int parsed_rele3 = 0;
static int parsed_buzzer = 0;
static int parsed_led = 0;
static char parsed_tipo_habilitacion[2];
static char parsed_ind_rechazo[2];
static bool stressloadcards = false;

static uint32_t bundle_read_u32_le(const uint8_t *p);
static bool bundle_is_safe_name(const char *name);

static const char *get_content_type(const char *uri)
{
    if (strstr(uri, ".js"))
        return "application/javascript";
    if (strstr(uri, ".css"))
        return "text/css";
    if (strstr(uri, ".html"))
        return "text/html";
    return "text/plain";
}

static void build_event_url(char *dst, size_t dst_size)
{
    size_t base_len = strlen(g_config.url_n33bec);
    const char *sep = (base_len > 0 && g_config.url_n33bec[base_len - 1] == '/') ? "" : "/";
    snprintf(dst, dst_size, "%s%smovieventos/evento", g_config.url_n33bec, sep);
}

static esp_err_t http_event_handler(esp_http_client_event_t *evt)
{
    switch (evt->event_id)
    {
    case HTTP_EVENT_ON_DATA:
        if (response_len + evt->data_len < sizeof(response_buffer) - 1)
        {
            memcpy(response_buffer + response_len, evt->data, evt->data_len);
            response_len += evt->data_len;
        }
        break;

    case HTTP_EVENT_ON_FINISH:
        response_buffer[response_len] = '\0';
        parsed_tipo_habilitacion[0] = 0;
        parsed_ind_rechazo[0] = 0;
        cJSON *root = cJSON_Parse(response_buffer);
        if (root)
        {
            cJSON *lector = cJSON_GetObjectItem(root, "lector");

            if (cJSON_IsObject(lector))
            {
                cJSON *rele1 = cJSON_GetObjectItem(lector, "rele1");
                cJSON *rele2 = cJSON_GetObjectItem(lector, "rele2");
                cJSON *rele3 = cJSON_GetObjectItem(lector, "rele3");
                cJSON *buzzer = cJSON_GetObjectItem(lector, "buzzer");
                cJSON *led = cJSON_GetObjectItem(lector, "led");
                cJSON *tipo_habilitacion = cJSON_GetObjectItem(lector, "tipo_habilitacion");
                cJSON *ind_rechazo = cJSON_GetObjectItem(lector, "ind_rechazo");

                parsed_rele1 = rele1 ? atoi(rele1->valuestring) : 0;
                parsed_rele2 = rele2 ? atoi(rele2->valuestring) : 0;
                parsed_rele3 = rele3 ? atoi(rele3->valuestring) : 0;
                parsed_buzzer = buzzer ? atoi(buzzer->valuestring) : 0;
                parsed_led = led ? atoi(led->valuestring) : 0;
                strncpy(parsed_tipo_habilitacion, (char *)tipo_habilitacion->valuestring, 1);
                strncpy(parsed_ind_rechazo, (char *)ind_rechazo->valuestring, 1);

                ESP_LOGI(TAG,
                         "resp: %s ",
                         response_buffer);

                ESP_LOGI(TAG,
                         "rele1=%d rele2=%d rele3=%d buzzer=%d led=%d tipo_habilitacion=%s ind_rechazo=%s ",
                         parsed_rele1, parsed_rele2, parsed_rele3,
                         parsed_buzzer, parsed_led, parsed_tipo_habilitacion, parsed_ind_rechazo);
            }

            cJSON_Delete(root);
        }
        else
        {
            ESP_LOGE(TAG, "Invalid JSON response");
        }

        response_len = 0;
        break;

    default:
        break;
    }

    return ESP_OK;
}

esp_err_t send_json(uint8_t event_id, uint8_t port_id, uint64_t value, uint32_t timeout)
{
    char event_url[256];
    set_led_color(110, 110, 0);





    build_event_url(event_url, sizeof(event_url));

    esp_http_client_config_t config = {
        .url = event_url,
        .timeout_ms = timeout,
        //        .crt_bundle_attach = esp_crt_bundle_attach,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);

    char post_data[512];
    char str_value[32];
    int check_card=0;
    if (event_id == 9 || event_id == 10 || event_id == 11)
    {
        uint32_t raw_wiegand = (uint32_t)value;

        uint8_t facility = (raw_wiegand >> 17) & 0xFF; // Bits 17 a 24 (8 bits)
        uint16_t card = (raw_wiegand >> 1) & 0xFFFF;   // Bits 1 a 16 (16 bits)
        check_card=1;
        event_id = 9;
        snprintf(str_value, sizeof(str_value), "%03u-%05u", facility, card);

        ESP_LOGI(TAG, "Tarjeta Wiegand26 -> RAW: %llu, FC: %u, Card: %u, String: %s",
                 (unsigned long long)value, facility, card, str_value);

        snprintf(str_value, sizeof(str_value), "%llu", (unsigned long long)value);

    }
    else
    {
        snprintf(str_value, sizeof(str_value), "%llu", (unsigned long long)value);
    }

    snprintf(post_data, sizeof(post_data),
             "{\"cod_tema\":\"%s/%lu/%d/%d\",\"valor\":\"%s\",\"event_id\":\"%d\",\"check_card\":\"%d\",\"tipo\":\"panel\"}",
             g_config.cod_tema,
             g_config.device_id,
             event_id,
             port_id,
             str_value,
             event_id,
             check_card);

    ESP_LOGI(TAG, "Send to N33BEC %s, content = %s", event_url, post_data);

    esp_http_client_set_method(client, HTTP_METHOD_POST);
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_header(client, "User-Agent", "ESP32-HTTP-Client/1.0");
    esp_http_client_set_post_field(client, post_data, strlen(post_data));

    esp_err_t err = esp_http_client_perform(client);

    if (err == ESP_OK)
    {
        int status_code = esp_http_client_get_status_code(client);

        if (status_code != 200 && status_code != 201)
            err = ESP_FAIL;
    }
    else
    {
        ESP_LOGE(TAG, "HTTP POST failed: %s", esp_err_to_name(err));
    }



    esp_http_client_close(client);
    esp_http_client_cleanup(client);


    if (err != ESP_OK)
        set_led_color(110, 0, 0);
    else
        set_led_color(0, 110, 0);

    return err;
}

esp_http_client_handle_t handle_send_card = NULL;
esp_err_t send_json_card(uint8_t event_id, uint8_t port_id, uint64_t value, uint32_t timeout, bool *ok, char *tipo_habilitacion)
{
    char event_url[256];

    set_led_color(110, 110, 0);


    build_event_url(event_url, sizeof(event_url));

    if (handle_send_card == NULL)
    {
        *ok = false;
        esp_http_client_config_t config = {
            .url = event_url,
            .timeout_ms = timeout,
            .event_handler = http_event_handler,
            .keep_alive_enable = true,
            .keep_alive_interval = 5,
            //            .crt_bundle_attach = esp_crt_bundle_attach,
        };

        handle_send_card = esp_http_client_init(&config);

        esp_http_client_set_method(handle_send_card, HTTP_METHOD_POST);
        esp_http_client_set_header(handle_send_card, "Content-Type", "application/json");
        esp_http_client_set_header(handle_send_card, "User-Agent", "ESP32-HTTP-Client/1.0");
    }
    char post_data[384];

    if (event_id == 9 || event_id == 10 || event_id == 11)
    {
        uint32_t raw_wiegand = (uint32_t)value;
        char str_value[32];
        uint8_t facility = (raw_wiegand >> 17) & 0xFF; // Bits 17 a 24 (8 bits)
        uint16_t card = (raw_wiegand >> 1) & 0xFFFF;   // Bits 1 a 16 (16 bits)

        snprintf(str_value, sizeof(str_value), "%03u-%05u", facility, card);

        ESP_LOGI(TAG, "Tarjeta Wiegand26 -> RAW: %llu, FC: %u, Card: %u, String: %s",
                 (unsigned long long)value, facility, card, str_value);
    }

    snprintf(post_data, sizeof(post_data),
             "{\"cod_tema\":\"%s/%u/%d/%d\",\"valor\":\"%llu\",\"event_id\":\"%d\",\"check_card\":\"%d\",\"tipo\":\"panel\"}",
             g_config.cod_tema,
             (unsigned int)g_config.device_id,
             (int)event_id,
             (int)port_id,
             value,
             (int)event_id,
             (event_id == 9) ? 1 : 0);

    ESP_LOGI(TAG, "Send to N33BEC %s, content = %s", event_url, post_data);

    // esp_http_client_set_post_field(handle_send_card, NULL,0);
    esp_http_client_set_post_field(handle_send_card, post_data, strlen(post_data));

    response_len = 0;
    parsed_rele1 = parsed_rele2 = parsed_rele3 = parsed_buzzer = parsed_led = 0;
    parsed_ind_rechazo[0] = 0;
    parsed_tipo_habilitacion[0] = 0;

    esp_err_t err = esp_http_client_perform(handle_send_card);

    if (err == ESP_OK)
    {
        int status_code = esp_http_client_get_status_code(handle_send_card);

        // 204 No Content -> Valid Permanent Card
        // 206 Partial Content -> Valid Temporary Card
        // 404 Not Found -> Card not valid / does not exist

        if (status_code != 200 && status_code != 201)
        {
            err = ESP_FAIL;
        }
        else
        {
            ESP_LOGI(TAG,
                     "HTTP POST Response parsed: rele1=%d rele2=%d rele3=%d "
                     "buzzer=%d led=%d tipo_habilitacion=%s ind_rechazo=%s",
                     parsed_rele1,
                     parsed_rele2,
                     parsed_rele3,
                     parsed_buzzer,
                     parsed_led,
                     parsed_tipo_habilitacion,
                     parsed_ind_rechazo);

            *ok = (parsed_ind_rechazo[0] == 79);
        }
    }
    else
    {
        ESP_LOGE(TAG, "HTTP POST failed: %s", esp_err_to_name(err));
    }
    if (parsed_tipo_habilitacion[0] == 0)
        parsed_tipo_habilitacion[0] = 'U';
    tipo_habilitacion[0] = parsed_tipo_habilitacion[0];
    if (err != ESP_OK)
    {
        esp_http_client_close(handle_send_card);
        esp_http_client_cleanup(handle_send_card);
        vTaskDelay(pdMS_TO_TICKS(1));
        handle_send_card = NULL;
    }


    if (err != ESP_OK)
        set_led_color(110, 0, 0);
    else
        set_led_color(0, 110, 0);

    return err;
}

static void url_encode(const char *src, char *dst, size_t dst_size)
{
    static const char hex_chars[] = "0123456789ABCDEF";
    size_t i = 0;

    while (*src && i + 3 < dst_size)
    {
        unsigned char c = (unsigned char)*src++;
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~')
        {
            dst[i++] = c;
        }
        else if (c == ' ')
        {
            dst[i++] = '+';
        }
        else
        {
            dst[i++] = '%';
            dst[i++] = hex_chars[c >> 4];
            dst[i++] = hex_chars[c & 0x0F];
        }
    }
    dst[i] = '\0';
}

esp_err_t get_card_list(bool force_full_sync)
{
    char url[512];
    char encoded_param[128];
    char param_value[300];
    uint32_t timeout = 15000;
    int64_t lastSyncId = force_full_sync ? -1 : getLastSyncId();

    snprintf(param_value, sizeof(param_value), "%s/%lu",
             g_config.cod_tema, (unsigned long)g_config.device_id);
    url_encode(param_value, encoded_param, sizeof(encoded_param));

    if (stressloadcards) {
        snprintf(url, sizeof(url), "%s/habiaccesos/tema?tema=%s&since=%lld&simular=1",
                 g_config.url_n33bec, encoded_param, lastSyncId);
    } else {
        snprintf(url, sizeof(url), "%s/habiaccesos/tema?tema=%s&since=%lld",
                 g_config.url_n33bec, encoded_param, lastSyncId);
    }

    esp_http_client_config_t config = {
        .url = url,
        .timeout_ms = timeout,
        //.buffer_size = 4096,
        .max_redirection_count = 5,
        // .crt_bundle_attach = esp_crt_bundle_attach,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client)
    {
        ESP_LOGE(TAG, "Failed to init HTTP client");
        return ESP_FAIL;
    }

    esp_http_client_set_method(client, HTTP_METHOD_GET);
    esp_http_client_set_header(client, "Accept", "application/json");
    esp_http_client_set_header(client, "User-Agent", "ESP32-HTTP-Client/1.0");

    ESP_LOGI(TAG, "Fetch card list from %s", url);

    esp_err_t err = esp_http_client_open(client, 0);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "open failed: %s", esp_err_to_name(err));
        esp_http_client_cleanup(client);
        return err;
    }

    ESP_LOGD(TAG, "status=%d, content_length=%d, chunked=%d",
             esp_http_client_get_status_code(client),
             esp_http_client_get_content_length(client),
             esp_http_client_is_chunked_response(client));
    ESP_LOGD(TAG, "heap=%lu largest=%lu",
             (unsigned long)esp_get_free_heap_size(),
             (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));

    int64_t content_length = esp_http_client_fetch_headers(client);
    if (content_length < 0)
    {
        ESP_LOGE(TAG, "fetch_headers failed");
        esp_http_client_cleanup(client);
        return ESP_FAIL;
    }

    int status_code = esp_http_client_get_status_code(client);
    if (status_code != 200 && status_code != 201)
    {
        ESP_LOGE(TAG, "Unexpected status code: %d", status_code);
        esp_http_client_cleanup(client);
        return ESP_FAIL;
    }

    if (lastSyncId == -1)
        card_mem_stream_empty();

    int64_t t_start = esp_timer_get_time();

    uint8_t chunk_buf[2048];
    int read_len;
    int added = 0;
    int deleted = 0;

    const char pattern_card[] = "\"c\":";
    const char pattern_last[] = "\"last_change_id\":";
    const char pattern_op[] = "\"o\":\"";
    enum
    {
        ST_SCAN,
        ST_READ_CARD,
        ST_READ_LAST_ID,
        ST_READ_OP,
    } state = ST_SCAN;

    size_t match_card = 0;
    size_t match_last = 0;
    size_t match_op = 0;

    uint64_t currentCard = 0;
    uint64_t currentLastId = 0;

    char currentOp[4];
    int opPos = 0;

    bool haveCard = false;
    bool haveOp = false;

    while ((read_len = esp_http_client_read(client, (char *)chunk_buf, sizeof(chunk_buf))) > 0)
    {
        // ESP_LOGD(TAG, "Read %d bytes from HTTP response %s", read_len, chunk_buf);
        ESP_LOGD(TAG, "Read %d bytes", read_len);
        for (int i = 0; i < read_len; i++)
        {
            char c = (char)chunk_buf[i];

            switch (state)
            {
            case ST_SCAN:
                if (c == pattern_card[match_card])
                {
                    match_card++;
                    if (match_card == strlen(pattern_card))
                    {
                        state = ST_READ_CARD;
                        currentCard = 0;
                        match_card = 0;
                        continue;
                    }
                }
                else
                {
                    match_card = (c == pattern_card[0]) ? 1 : 0;
                }
                if (c == pattern_last[match_last])
                {
                    match_last++;
                    if (match_last == strlen(pattern_last))
                    {
                        state = ST_READ_LAST_ID;
                        currentLastId = 0;
                        match_last = 0;
                        continue;
                    }
                }
                else
                {
                    match_last = (c == pattern_last[0]) ? 1 : 0;
                }
                if (c == pattern_op[match_op])
                {
                    match_op++;
                    if (match_op == strlen(pattern_op))
                    {
                        state = ST_READ_OP;
                        opPos = 0;
                        memset(currentOp, 0, sizeof(currentOp));
                        match_op = 0;
                        continue;
                    }
                }
                else
                {
                    match_op = (c == pattern_op[0]) ? 1 : 0;
                }
                break;
            case ST_READ_CARD:
                if (c >= '0' && c <= '9')
                {
                    currentCard = currentCard * 10ULL + (uint64_t)(c - '0');
                }
                else
                {
                    haveCard = true;
                    state = ST_SCAN;
                }
                break;
            case ST_READ_LAST_ID:
                if (c >= '0' && c <= '9')
                {
                    currentLastId = currentLastId * 10ULL + (uint64_t)(c - '0');
                }
                else
                {
                    state = ST_SCAN;
                }
                break;
            case ST_READ_OP:
                if (c != '"' && opPos < 3)
                {
                    currentOp[opPos++] = c;
                }
                else
                {
                    currentOp[opPos] = 0;
                    haveOp = true;
                    state = ST_SCAN;
                }
                break;
            }
            if (haveCard && haveOp)
            {
                if (lastSyncId == -1)
                {
                    if (strcmp(currentOp, "ADD") == 0)
                    {
                        if (!card_mem_stream_add(currentCard))
                            goto goto_end;
                        added++;
                    }
                }
                else
                {
                    if (strcmp(currentOp, "ADD") == 0)
                    {
                        //card_mem_add(currentCard);
                        card_mem_stream_add(currentCard);
                        added++;
                    }
                    else if (strcmp(currentOp, "DEL") == 0)
                    {
                        //card_mem_del(currentCard);
                        card_mem_stream_del(currentCard);
                        deleted++;
                    }
                }
                if ((added % 1000) == 0 && added > 0)
                {
                    ESP_LOGI(TAG, "Processed %d cards", added);
                }
                haveCard = false;
                haveOp = false;
                currentCard = 0;
                memset(currentOp, 0, sizeof(currentOp));
            }
        }
    }
/*
    if (state == ST_READ_NUM && current_num != 0)
    {
        if (!card_mem_stream_add(current_num))
            goto goto_end;
        added++;
    }
*/
goto_end:
    int64_t dt_us = esp_timer_get_time() - t_start;
    esp_http_client_close(client);
    esp_http_client_cleanup(client);

//    if (lastSyncId == -1)
    if (currentLastId > 0 && currentLastId != lastSyncId)
        setLastSyncId(currentLastId); 

    int64_t t2= esp_timer_get_time();    
    if (added || deleted) card_mem_sync();
    int64_t snk_us= esp_timer_get_time() - t2;

    ESP_LOGI(TAG, "Card list updated: %d cards added, %d deleted, time=%lldus, sync time=%lldus id=%lld", added, deleted, (long long)dt_us,snk_us,currentLastId);
    return ESP_OK;
}


static esp_err_t static_file_handler(httpd_req_t *req)
{
    char filepath[516];

    if (strcmp(req->uri, "/") == 0)
    {
        snprintf(filepath, sizeof(filepath), "/fs/index.html");
    }
    else
    {
        snprintf(filepath, sizeof(filepath), "/fs%s", req->uri);
    }
    ESP_LOGW(TAG, "Input URI: %s, Filepath: %s", req->uri, filepath);

    FILE *f = fopen(filepath, "r");
    if (!f)
    {
        ESP_LOGW(TAG, "File not found: %s", filepath);
        return httpd_resp_send_404(req);
    }

    httpd_resp_set_type(req, get_content_type(filepath));

    char buf[256];
    size_t r;
    while ((r = fread(buf, 1, sizeof(buf), f)))
    {
        httpd_resp_send_chunk(req, buf, r);
    }
    fclose(f);
    httpd_resp_send_chunk(req, NULL, 0);
    return ESP_OK;
}

static esp_err_t del_card(httpd_req_t *req)
{
    char buf[64];
    int len = httpd_req_recv(req, buf, sizeof(buf) - 1);
    if (len < 0)
        len = 0;
    buf[len] = 0;

    uint64_t id = strtoull(buf, NULL, 10);
    card_mem_del(id);

    httpd_resp_sendstr(req, "OK");
    return ESP_OK;
}

static esp_err_t get_logs(httpd_req_t *req)
{
    return log_read_all_json(req);
}
/*
static esp_err_t get_logs(httpd_req_t *req)
{

    char *json = log_read_all_json();
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, json);
    free(json);

    return ESP_OK;
}*/

static esp_err_t get_cards(httpd_req_t *req)
{
    return http_send_cards(req);
}

static esp_err_t add_card(httpd_req_t *req)
{
    char buf[64];
    int len = httpd_req_recv(req, buf, sizeof(buf) - 1);
    if (len < 0)
        len = 0;

    buf[len] = 0;

    uint64_t id = strtoull(buf, NULL, 10);
    card_mem_add(id);
    httpd_resp_sendstr(req, "OK");
    return ESP_OK;
}

static esp_err_t simulate_card(httpd_req_t *req)
{
    char buf[128];
    int len = httpd_req_recv(req, buf, sizeof(buf) - 1);
    if (len <= 0)
    {
        httpd_resp_sendstr(req, "ERR: recv");
        return ESP_FAIL;
    }
    if (len < 0)
        len = 0;
    buf[len] = 0;

    cJSON *json = cJSON_Parse(buf);
    if (!json)
    {
        httpd_resp_sendstr(req, "ERR: invalid json");
        return ESP_FAIL;
    }

    cJSON *card_item = cJSON_GetObjectItemCaseSensitive(json, "card");
    cJSON *reader_item = cJSON_GetObjectItemCaseSensitive(json, "reader");

    if (!cJSON_IsNumber(card_item) || !cJSON_IsNumber(reader_item))
    {
        cJSON_Delete(json);
        httpd_resp_sendstr(req, "ERR: invalid fields");
        return ESP_FAIL;
    }

    uint64_t card_value = card_item->valuedouble;
    int port_id = reader_item->valuedouble;

    cJSON_Delete(json);

    evt_t e = {.card = card_value, .port_id = port_id};

    if (xQueueSendToBack(event_queue, &e, 0) != pdTRUE)
        ESP_LOGW(TAG, "wiegand_tsk: event queue full, card=%llu", card_value);
    else
        ESP_LOGI(TAG, "wiegand_tsk: queued card=%llu from reader %d", card_value, port_id);

    httpd_resp_sendstr(req, "OK");
    return ESP_OK;
}

static esp_err_t test_relay(httpd_req_t *req)
{
    char buf[128];
    int len = httpd_req_recv(req, buf, sizeof(buf) - 1);
    if (len <= 0)
    {
        httpd_resp_sendstr(req, "ERR: recv");
        return ESP_FAIL;
    }
    if (len < 0)
        len = 0;
    buf[len] = 0;

    cJSON *json = cJSON_Parse(buf);
    if (!json)
    {
        httpd_resp_sendstr(req, "ERR: invalid json");
        return ESP_FAIL;
    }

    cJSON *item = cJSON_GetObjectItemCaseSensitive(json, "target");
    if (!cJSON_IsString(item))
    {
        cJSON_Delete(json);
        httpd_resp_sendstr(req, "ERR: invalid target");
        return ESP_FAIL;
    }

    const char *target = item->valuestring;
    uint8_t event_id = 0;
    uint8_t port_id = 0;
    uint64_t value = 0;

    if (strcmp(target, "rex1") == 0)
    {
        pulse_output_by_relay(g_config.rex1_relay_number, g_config.rex1_relay_duration_ms);
        event_id = 6;
        port_id = 1;
    }
    else if (strcmp(target, "rex2") == 0)
    {
        pulse_output_by_relay(g_config.rex2_relay_number, g_config.rex2_relay_duration_ms);
        event_id = 6;
        port_id = 2;
    }
    else if (strcmp(target, "port1") == 0)
    {
        pulse_output_by_relay(g_config.port1_relay_number, g_config.port1_relay_duration_ms);
        pulse_output_by_relay(g_config.port1_relay2_number, g_config.port1_relay2_duration_ms);
        event_id = 10;
        port_id = 1;
    }
    else if (strcmp(target, "port2") == 0)
    {
        pulse_output_by_relay(g_config.port2_relay_number, g_config.port2_relay_duration_ms);
        pulse_output_by_relay(g_config.port2_relay2_number, g_config.port2_relay2_duration_ms);
        event_id = 10;
        port_id = 2;
    }
    else
    {
        cJSON_Delete(json);
        httpd_resp_sendstr(req, "ERR: unknown target");
        return ESP_FAIL;
    }

    dispatch_log_event(event_id, port_id, value, 0);
    cJSON_Delete(json);
    httpd_resp_sendstr(req, "OK");
    return ESP_OK;
}

static esp_err_t simulate_barrier(httpd_req_t *req)
{
    char buf[128];
    int len = httpd_req_recv(req, buf, sizeof(buf) - 1);
    if (len <= 0)
    {
        httpd_resp_sendstr(req, "ERR: recv");
        return ESP_FAIL;
    }
    if (len < 0)
        len = 0;
    buf[len] = 0;

    cJSON *json = cJSON_Parse(buf);
    if (!json)
    {
        httpd_resp_sendstr(req, "ERR: invalid json");
        return ESP_FAIL;
    }

    cJSON *item = cJSON_GetObjectItemCaseSensitive(json, "target");
    if (!cJSON_IsString(item))
    {
        cJSON_Delete(json);
        httpd_resp_sendstr(req, "ERR: invalid target");
        return ESP_FAIL;
    }

    const char *target = item->valuestring;

    if (strcmp(target, "rex1") == 0)
    {
        barrier_trigger_open();
        dispatch_log_event(6, 1, 0, 0);
    }
    else if (strcmp(target, "rex2") == 0)
    {
        barrier_trigger_open();
        dispatch_log_event(6, 2, 0, 0);
    }
    else if (strcmp(target, "loop") == 0)
    {
        // cJSON *state = cJSON_GetObjectItemCaseSensitive(json, "state");
        // bool on = state ? (bool)cJSON_IsTrue(state) : true;
        gpio_set_level(LOOP_GPIO, !gpio_get_level(LOOP_GPIO));
    }
    else if (strcmp(target, "finish_up") == 0)
    {
        // cJSON *state = cJSON_GetObjectItemCaseSensitive(json, "state");
        // bool on = state ? (bool)cJSON_IsTrue(state) : true;
        gpio_set_level(FINISH_UP_GPIO, !gpio_get_level(FINISH_UP_GPIO));
    }
    else if (strcmp(target, "finish_down") == 0)
    {
        // cJSON *state = cJSON_GetObjectItemCaseSensitive(json, "state");
        // bool on = state ? (bool)cJSON_IsTrue(state) : true;
        gpio_set_level(FINISH_DOWN_GPIO, !gpio_get_level(FINISH_DOWN_GPIO));
    }
    else
    {
        cJSON_Delete(json);
        httpd_resp_sendstr(req, "ERR: unknown target");
        return ESP_FAIL;
    }

    cJSON_Delete(json);
    httpd_resp_sendstr(req, "OK");
    return ESP_OK;
}

static esp_err_t post_config(httpd_req_t *req)
{
    size_t len = req->content_len;
    if (len == 0 || len > 4096)
    {
        httpd_resp_sendstr(req, "ERR: invalid content length");
        return ESP_FAIL;
    }

    char *buf = malloc(len + 1);
    if (!buf)
    {
        httpd_resp_sendstr(req, "ERR: alloc");
        return ESP_FAIL;
    }

    int r = httpd_req_recv(req, buf, len);
    if (r <= 0)
    {
        free(buf);
        httpd_resp_sendstr(req, "ERR: recv");
        return ESP_FAIL;
    }
    if (r < 0)
        r = 0;
    buf[r] = 0;

    config_t cfg;
    if (config_load(&cfg) != ESP_OK)
    {
        // start from defaults if load fails
    }

    cJSON *json = cJSON_Parse(buf);
    free(buf);
    if (!json)
    {
        httpd_resp_sendstr(req, "ERR: invalid json");
        return ESP_FAIL;
    }

    cJSON *item = NULL;
    item = cJSON_GetObjectItemCaseSensitive(json, "rex1_relay_gpio");
    if (cJSON_IsNumber(item))
    {
        uint8_t relay_num = (uint8_t)item->valuedouble;
        if (relay_num <= 3)
            cfg.rex1_relay_number = relay_num;
    }
    item = cJSON_GetObjectItemCaseSensitive(json, "rex2_relay_gpio");
    if (cJSON_IsNumber(item))
    {
        uint8_t relay_num = (uint8_t)item->valuedouble;
        if (relay_num <= 3)
            cfg.rex2_relay_number = relay_num;
    }
    item = cJSON_GetObjectItemCaseSensitive(json, "port1_relay_gpio");
    if (cJSON_IsNumber(item))
    {
        uint8_t relay_num = (uint8_t)item->valuedouble;
        if (relay_num <= 3)
            cfg.port1_relay_number = relay_num;
    }
    item = cJSON_GetObjectItemCaseSensitive(json, "port1_relay2_gpio");
    if (cJSON_IsNumber(item))
    {
        uint8_t relay_num = (uint8_t)item->valuedouble;
        if (relay_num <= 3)
            cfg.port1_relay2_number = relay_num;
    }
    item = cJSON_GetObjectItemCaseSensitive(json, "port2_relay_gpio");
    if (cJSON_IsNumber(item))
    {
        uint8_t relay_num = (uint8_t)item->valuedouble;
        if (relay_num <= 3)
            cfg.port2_relay_number = relay_num;
    }
    item = cJSON_GetObjectItemCaseSensitive(json, "port2_relay2_gpio");
    if (cJSON_IsNumber(item))
    {
        uint8_t relay_num = (uint8_t)item->valuedouble;
        if (relay_num <= 3)
            cfg.port2_relay2_number = relay_num;
    }
    item = cJSON_GetObjectItemCaseSensitive(json, "input_debounce_ms");
    if (cJSON_IsNumber(item))
        cfg.input_debounce_ms = (uint32_t)item->valuedouble;
    item = cJSON_GetObjectItemCaseSensitive(json, "device_id");
    if (cJSON_IsNumber(item))
        cfg.device_id = (uint32_t)item->valuedouble;

    item = cJSON_GetObjectItemCaseSensitive(json, "rex1_relay_duration_ms");
    if (cJSON_IsNumber(item))
        cfg.rex1_relay_duration_ms = (uint32_t)item->valuedouble;
    item = cJSON_GetObjectItemCaseSensitive(json, "rex2_relay_duration_ms");
    if (cJSON_IsNumber(item))
        cfg.rex2_relay_duration_ms = (uint32_t)item->valuedouble;
    item = cJSON_GetObjectItemCaseSensitive(json, "port1_relay_duration_ms");
    if (cJSON_IsNumber(item))
        cfg.port1_relay_duration_ms = (uint32_t)item->valuedouble;
    item = cJSON_GetObjectItemCaseSensitive(json, "port1_relay2_duration_ms");
    if (cJSON_IsNumber(item))
        cfg.port1_relay2_duration_ms = (uint32_t)item->valuedouble;
    item = cJSON_GetObjectItemCaseSensitive(json, "port2_relay_duration_ms");
    if (cJSON_IsNumber(item))
        cfg.port2_relay_duration_ms = (uint32_t)item->valuedouble;
    item = cJSON_GetObjectItemCaseSensitive(json, "port2_relay2_duration_ms");
    if (cJSON_IsNumber(item))
        cfg.port2_relay2_duration_ms = (uint32_t)item->valuedouble;

    item = cJSON_GetObjectItemCaseSensitive(json, "url_n33bec");
    if (cJSON_IsString(item) && (item->valuestring != NULL))
        strncpy(cfg.url_n33bec, item->valuestring, sizeof(cfg.url_n33bec) - 1);
    cfg.url_n33bec[sizeof(cfg.url_n33bec) - 1] = '\0'; // Ensure null termination

    item = cJSON_GetObjectItemCaseSensitive(json, "cod_tema");
    if (cJSON_IsString(item) && (item->valuestring != NULL))
        strncpy(cfg.cod_tema, item->valuestring, sizeof(cfg.cod_tema) - 1);
    cfg.cod_tema[sizeof(cfg.cod_tema) - 1] = '\0'; // Ensure null termination

    item = cJSON_GetObjectItemCaseSensitive(json, "keep_alive_secs");
    if (cJSON_IsNumber(item))
        cfg.keep_alive_secs = (uint32_t)item->valuedouble;

    item = cJSON_GetObjectItemCaseSensitive(json, "door_alarm_secs");
    if (cJSON_IsNumber(item))
        cfg.door_alarm_secs = (uint32_t)item->valuedouble;

    item = cJSON_GetObjectItemCaseSensitive(json, "door_open_alarm_buzzer_duration_secs");
    if (cJSON_IsNumber(item))
        cfg.door_open_alarm_buzzer_duration_secs = (uint32_t)item->valuedouble;

    item = cJSON_GetObjectItemCaseSensitive(json, "invert_door1");
    if (cJSON_IsNumber(item))
        cfg.invert_door1 = (uint8_t)item->valuedouble;

    item = cJSON_GetObjectItemCaseSensitive(json, "invert_door2");
    if (cJSON_IsNumber(item))
        cfg.invert_door2 = (uint8_t)item->valuedouble;

    cJSON_Delete(json);

    if (config_save(&cfg) != ESP_OK)
    {
        httpd_resp_sendstr(req, "ERR: save failed");
        return ESP_FAIL;
    }

    httpd_resp_sendstr(req, "OK");
    return ESP_OK;
}

static esp_err_t get_barrier_config(httpd_req_t *req)
{

    cJSON *json = cJSON_CreateObject();
    if (!json)
    {
        httpd_resp_sendstr(req, "ERR: alloc json");
        return ESP_FAIL;
    }

    cJSON_AddNumberToObject(json, "barrier_opening_ms", g_barrier_config.barrier_opening_ms);
    cJSON_AddNumberToObject(json, "barrier_closing_ms", g_barrier_config.barrier_closing_ms);
    cJSON_AddNumberToObject(json, "barrier_open_ms", g_barrier_config.barrier_open_ms);
    cJSON_AddNumberToObject(json, "loop_active_high", g_barrier_config.loop_active_high);
    cJSON_AddNumberToObject(json, "loop_no_object_threshold_secs", g_barrier_config.loop_no_object_threshold_secs);
    cJSON_AddNumberToObject(json, "motor_speed_percent", g_barrier_config.motor_speed_percent);

    char *s = cJSON_PrintUnformatted(json);
    cJSON_Delete(json);
    if (!s)
    {
        httpd_resp_sendstr(req, "ERR: print json");
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, s);
    free(s);
    return ESP_OK;
}

static esp_err_t post_barrier_config(httpd_req_t *req)
{
    size_t len = req->content_len;
    if (len == 0 || len > 256)
    {
        httpd_resp_sendstr(req, "ERR: invalid content length");
        return ESP_FAIL;
    }

    char *buf = malloc(len + 1);
    if (!buf)
    {
        httpd_resp_sendstr(req, "ERR: alloc");
        return ESP_FAIL;
    }

    int r = httpd_req_recv(req, buf, len);
    if (r <= 0)
    {
        free(buf);
        httpd_resp_sendstr(req, "ERR: recv");
        return ESP_FAIL;
    }
    buf[r] = 0;

    barrier_config_t cfg;
    if (barrier_config_load(&cfg) != ESP_OK)
    {
        ESP_LOGW(TAG, "post_barrier_config: using defaults");
    }

    cJSON *json = cJSON_Parse(buf);
    free(buf);
    if (!json)
    {
        httpd_resp_sendstr(req, "ERR: invalid json");
        return ESP_FAIL;
    }

    cJSON *item = NULL;
    item = cJSON_GetObjectItemCaseSensitive(json, "barrier_opening_ms");
    if (cJSON_IsNumber(item))
        cfg.barrier_opening_ms = (uint32_t)item->valuedouble;

    item = cJSON_GetObjectItemCaseSensitive(json, "barrier_closing_ms");
    if (cJSON_IsNumber(item))
        cfg.barrier_closing_ms = (uint32_t)item->valuedouble;

    item = cJSON_GetObjectItemCaseSensitive(json, "barrier_open_ms");
    if (cJSON_IsNumber(item))
        cfg.barrier_open_ms = (uint32_t)item->valuedouble;

    item = cJSON_GetObjectItemCaseSensitive(json, "loop_active_high");
    if (cJSON_IsNumber(item))
        cfg.loop_active_high = (uint8_t)(item->valuedouble ? 1 : 0);

    item = cJSON_GetObjectItemCaseSensitive(json, "loop_no_object_threshold_secs");
    if (cJSON_IsNumber(item))
        cfg.loop_no_object_threshold_secs = (uint32_t)item->valuedouble;

    item = cJSON_GetObjectItemCaseSensitive(json, "motor_speed_percent");
    if (cJSON_IsNumber(item))
        cfg.motor_speed_percent = (uint8_t)item->valuedouble;

    cJSON_Delete(json);

    if (barrier_config_save(&cfg) != ESP_OK)
    {
        httpd_resp_sendstr(req, "ERR: save failed");
        return ESP_FAIL;
    }

    g_barrier_config = cfg;

    httpd_resp_sendstr(req, "OK");
    return ESP_OK;
}

static esp_err_t get_version(httpd_req_t *req)
{
    size_t total_bytes = 0;
    size_t used_bytes = 0;
    size_t free_bytes = 0;

    if (esp_littlefs_info("storage", &total_bytes, &used_bytes) == ESP_OK && total_bytes >= used_bytes)
    {
        free_bytes = total_bytes - used_bytes;
    }

    const esp_app_desc_t *app_desc = esp_app_get_description();

    char version_json[256];
    snprintf(version_json, sizeof(version_json),
             "{\"version\":\"%s\",\"fs_total_bytes\":%u,\"fs_free_bytes\":%u,\"date\":\"%s\",\"time\":\"%s\",\"version_ota\":\"%s\"}",
             PROJECT_VERSION, (unsigned)total_bytes, (unsigned)free_bytes, app_desc->date, app_desc->time, app_desc->version);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, version_json);
    return ESP_OK;
}

static esp_err_t get_config(httpd_req_t *req)
{

    cJSON *json = cJSON_CreateObject();
    if (!json)
    {
        httpd_resp_sendstr(req, "ERR: alloc json");
        return ESP_FAIL;
    }

    cJSON_AddNumberToObject(json, "rex1_relay_gpio", g_config.rex1_relay_number);
    cJSON_AddNumberToObject(json, "rex2_relay_gpio", g_config.rex2_relay_number);
    cJSON_AddNumberToObject(json, "port1_relay_gpio", g_config.port1_relay_number);
    cJSON_AddNumberToObject(json, "port1_relay2_gpio", g_config.port1_relay2_number);
    cJSON_AddNumberToObject(json, "port2_relay_gpio", g_config.port2_relay_number);
    cJSON_AddNumberToObject(json, "port2_relay2_gpio", g_config.port2_relay2_number);
    cJSON_AddNumberToObject(json, "rex1_relay_duration_ms", g_config.rex1_relay_duration_ms);
    cJSON_AddNumberToObject(json, "rex2_relay_duration_ms", g_config.rex2_relay_duration_ms);
    cJSON_AddNumberToObject(json, "port1_relay_duration_ms", g_config.port1_relay_duration_ms);
    cJSON_AddNumberToObject(json, "port1_relay2_duration_ms", g_config.port1_relay2_duration_ms);
    cJSON_AddNumberToObject(json, "port2_relay_duration_ms", g_config.port2_relay_duration_ms);
    cJSON_AddNumberToObject(json, "port2_relay2_duration_ms", g_config.port2_relay2_duration_ms);
    cJSON_AddStringToObject(json, "url_n33bec", g_config.url_n33bec);
    cJSON_AddStringToObject(json, "cod_tema", g_config.cod_tema);
    cJSON_AddNumberToObject(json, "input_debounce_ms", g_config.input_debounce_ms);
    cJSON_AddNumberToObject(json, "device_id", g_config.device_id);
    cJSON_AddNumberToObject(json, "keep_alive_secs", g_config.keep_alive_secs);
    cJSON_AddNumberToObject(json, "door_alarm_secs", g_config.door_alarm_secs);
    cJSON_AddNumberToObject(json, "door_open_alarm_buzzer_duration_secs", g_config.door_open_alarm_buzzer_duration_secs);
    cJSON_AddNumberToObject(json, "invert_door1", g_config.invert_door1);
    cJSON_AddNumberToObject(json, "invert_door2", g_config.invert_door2);

    char *s = cJSON_PrintUnformatted(json);
    cJSON_Delete(json);
    if (!s)
    {
        httpd_resp_sendstr(req, "ERR: print json");
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, s);
    free(s);
    return ESP_OK;
}

static esp_err_t dpp_bootstrap_handler(httpd_req_t *req)
{
    esp_err_t err = dpp_trigger_bootstrap();
    httpd_resp_set_type(req, "text/plain");
    if (err == ESP_OK)
    {
        httpd_resp_sendstr(req, "OK");
    }
    else
    {
        char buf[64];
        snprintf(buf, sizeof(buf), "ERR: %s", esp_err_to_name(err));
        httpd_resp_sendstr(req, buf);
    }
    return ESP_OK;
}

static esp_err_t wifi_connect_handler(httpd_req_t *req)
{
    esp_err_t err;
    size_t len = req->content_len;
    if (len == 0 || len > 256)
    {
        httpd_resp_sendstr(req, "ERR: invalid content length");
        return ESP_FAIL;
    }

    char *buf = malloc(len + 1);
    if (!buf)
    {
        httpd_resp_sendstr(req, "ERR: alloc");
        return ESP_FAIL;
    }
    int r = httpd_req_recv(req, buf, len);
    if (r <= 0)
    {
        free(buf);
        httpd_resp_sendstr(req, "ERR: recv");
        return ESP_FAIL;
    }
    buf[r] = '\0';

    cJSON *json = cJSON_Parse(buf);
    free(buf);
    if (!json)
    {
        httpd_resp_sendstr(req, "ERR: invalid json");
        return ESP_FAIL;
    }

    cJSON *ssid_item = cJSON_GetObjectItemCaseSensitive(json, "ssid");
    cJSON *pass_item = cJSON_GetObjectItemCaseSensitive(json, "password");

    if (!cJSON_IsString(ssid_item) || ssid_item->valuestring == NULL || ssid_item->valuestring[0] == '\0')
    {
        cJSON_Delete(json);
        httpd_resp_sendstr(req, "ERR: missing ssid");
        return ESP_FAIL;
    }

    const char *pass = (cJSON_IsString(pass_item) && pass_item->valuestring) ? pass_item->valuestring : "";

    err = wifi_save_credentials(ssid_item->valuestring, pass);
    if (err == ESP_OK)
    {
        err = wifi_sta_start();
    }

    cJSON_Delete(json);

    httpd_resp_set_type(req, "text/plain");
    if (err == ESP_OK)
    {
        httpd_resp_sendstr(req, "OK");
    }
    else
    {
        char out[96];
        snprintf(out, sizeof(out), "ERR: %s", esp_err_to_name(err));
        httpd_resp_sendstr(req, out);
    }
    return ESP_OK;
}

static esp_err_t wifi_credentials_handler(httpd_req_t *req)
{
    char ssid[33] = {0};
    char pass[64] = {0};

    cJSON *json = cJSON_CreateObject();
    if (!json)
    {
        httpd_resp_sendstr(req, "ERR: alloc");
        return ESP_FAIL;
    }

    if (wifi_get_credentials(ssid, sizeof(ssid), pass, sizeof(pass)) == ESP_OK)
    {
        cJSON_AddStringToObject(json, "ssid", ssid);
        cJSON_AddBoolToObject(json, "configured", true);
        cJSON_AddNumberToObject(json, "has_password", pass[0] != '\0' ? 1 : 0);
    }
    else
    {
        cJSON_AddBoolToObject(json, "configured", false);
    }

    char *s = cJSON_PrintUnformatted(json);
    cJSON_Delete(json);
    if (!s)
    {
        httpd_resp_sendstr(req, "ERR: print");
        return ESP_FAIL;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, s);
    free(s);
    return ESP_OK;
}

static esp_err_t wifi_clear_handler(httpd_req_t *req)
{
    esp_err_t err = wifi_clear_credentials();
    httpd_resp_set_type(req, "text/plain");
    if (err == ESP_OK)
    {
        httpd_resp_sendstr(req, "OK");
    }
    else
    {
        char buf[64];
        snprintf(buf, sizeof(buf), "ERR: %s", esp_err_to_name(err));
        httpd_resp_sendstr(req, buf);
    }
    return ESP_OK;
}


#define UPDATE_BUNDLE_MAGIC "ACN2"
#define UPDATE_BUNDLE_VERSION 1

static uint32_t bundle_read_u32_le(const uint8_t *p)
{
    return ((uint32_t)p[0]) |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static bool bundle_is_safe_name(const char *name)
{
    if (!name || name[0] == '\0')
    {
        return false;
    }

    if (strchr(name, '/') || strchr(name, '\\'))
    {
        return false;
    }

    if (strstr(name, ".."))
    {
        return false;
    }

    return true;
}

static esp_err_t read_exact(httpd_req_t *req, uint8_t *buf, size_t len)
{
    size_t received = 0;
    while (received < len)
    {
        int recv_len = httpd_req_recv(req, (char *)buf + received, len - received);
        if (recv_len <= 0)
        {
            ESP_LOGE(TAG, "Failed to receive %u bytes from request", (unsigned)len);
            return ESP_FAIL;
        }
        if (recv_len < 0)
            recv_len = 0;
        received += (size_t)recv_len;
    }
    return ESP_OK;
}

static esp_err_t skip_exact(httpd_req_t *req, size_t len)
{
    uint8_t buf[256];
    size_t remaining = len;
    while (remaining > 0)
    {
        size_t chunk = (remaining > sizeof(buf)) ? sizeof(buf) : remaining;
        if (read_exact(req, buf, chunk) != ESP_OK)
        {
            return ESP_FAIL;
        }
        remaining -= chunk;
    }
    return ESP_OK;
}

static esp_err_t apply_web_bundle_stream(httpd_req_t *req, size_t content_len)
{
    if (content_len == 0 || content_len > 512 * 1024)
    {
        ESP_LOGE(TAG, "Invalid bundle size: %u", (unsigned)content_len);
        httpd_resp_sendstr(req, "ERR: invalid bundle size");
        return ESP_FAIL;
    }

    uint8_t header[12];
    if (read_exact(req, header, sizeof(header)) != ESP_OK)
    {
        httpd_resp_sendstr(req, "ERR: bundle recv");
        return ESP_FAIL;
    }

    if (memcmp(header, "WAB1", 4) != 0)
    {
        httpd_resp_sendstr(req, "ERR: invalid bundle format");
        return ESP_FAIL;
    }

    uint32_t version = bundle_read_u32_le(header + 4);
    if (version != 1)
    {
        httpd_resp_sendstr(req, "ERR: unsupported bundle version");
        return ESP_FAIL;
    }

    uint32_t file_count = bundle_read_u32_le(header + 8);
    uint32_t written = 0;
    size_t consumed = 12;

    for (uint32_t i = 0; i < file_count; ++i)
    {
        if (consumed + 4 > content_len)
        {
            httpd_resp_sendstr(req, "ERR: truncated bundle header");
            return ESP_FAIL;
        }

        uint8_t name_len_buf[4];
        if (read_exact(req, name_len_buf, sizeof(name_len_buf)) != ESP_OK)
        {
            httpd_resp_sendstr(req, "ERR: bundle recv");
            return ESP_FAIL;
        }
        uint32_t name_len = bundle_read_u32_le(name_len_buf);
        consumed += 4;

        if (consumed + name_len > content_len)
        {
            httpd_resp_sendstr(req, "ERR: truncated bundle filename");
            return ESP_FAIL;
        }

        char filename[128];
        if (name_len >= sizeof(filename))
        {
            httpd_resp_sendstr(req, "ERR: filename too long");
            return ESP_FAIL;
        }

        if (read_exact(req, (uint8_t *)filename, name_len) != ESP_OK)
        {
            httpd_resp_sendstr(req, "ERR: bundle recv");
            return ESP_FAIL;
        }
        filename[name_len] = '\0';
        consumed += name_len;

        uint8_t data_len_buf[4];
        if (read_exact(req, data_len_buf, sizeof(data_len_buf)) != ESP_OK)
        {
            httpd_resp_sendstr(req, "ERR: bundle recv");
            return ESP_FAIL;
        }
        uint32_t data_len = bundle_read_u32_le(data_len_buf);
        consumed += 4;

        if (consumed + data_len > content_len)
        {
            httpd_resp_sendstr(req, "ERR: truncated bundle data");
            return ESP_FAIL;
        }

        if (strcmp(filename, "log.dat") == 0 || strcmp(filename, "log.txt") == 0)
        {
            consumed += data_len;
            if (skip_exact(req, data_len) != ESP_OK)
            {
                httpd_resp_sendstr(req, "ERR: bundle recv");
                return ESP_FAIL;
            }
            continue;
        }

        if (!bundle_is_safe_name(filename))
        {
            ESP_LOGW(TAG, "Ignoring unsafe bundle entry: %s", filename);
            consumed += data_len;
            if (skip_exact(req, data_len) != ESP_OK)
            {
                httpd_resp_sendstr(req, "ERR: bundle recv");
                return ESP_FAIL;
            }
            continue;
        }

        char filepath[160];
        snprintf(filepath, sizeof(filepath), "/fs/%s", filename);

        FILE *f = fopen(filepath, "wb");
        if (!f)
        {
            ESP_LOGE(TAG, "Failed to open bundle file for write: %s", filepath);
            httpd_resp_sendstr(req, "ERR: open bundle file");
            return ESP_FAIL;
        }

        uint8_t buf[1024];
        size_t remaining = data_len;
        while (remaining > 0)
        {
            size_t chunk = (remaining > sizeof(buf)) ? sizeof(buf) : remaining;
            if (read_exact(req, buf, chunk) != ESP_OK)
            {
                fclose(f);
                httpd_resp_sendstr(req, "ERR: bundle recv");
                return ESP_FAIL;
            }
            if (fwrite(buf, 1, chunk, f) != chunk)
            {
                ESP_LOGE(TAG, "Failed to write bundle file: %s", filepath);
                fclose(f);
                httpd_resp_sendstr(req, "ERR: write bundle file");
                return ESP_FAIL;
            }
            remaining -= chunk;
        }

        fclose(f);
        consumed += data_len;
        written++;
    }

    ESP_LOGI(TAG, "Web bundle updated: %u files", written);
    return ESP_OK;
}

static esp_err_t actions_handler(httpd_req_t *req)
{
    size_t len = req->content_len;
    if (len == 0 || len > 256)
    {
        httpd_resp_sendstr(req, "ERR: invalid content length");
        return ESP_FAIL;
    }

    char buf[257];
    int r = httpd_req_recv(req, buf, len);
    if (r <= 0)
    {
        httpd_resp_sendstr(req, "ERR: recv");
        return ESP_FAIL;
    }
    if (r < 0)
        r = 0;
    buf[r] = 0;

    cJSON *json = cJSON_Parse(buf);
    if (!json)
    {
        httpd_resp_sendstr(req, "ERR: invalid json");
        return ESP_FAIL;
    }

    cJSON *action_item = cJSON_GetObjectItemCaseSensitive(json, "action");
    if (!cJSON_IsString(action_item) || action_item->valuestring == NULL)
    {
        cJSON_Delete(json);
        httpd_resp_sendstr(req, "ERR: missing action");
        return ESP_FAIL;
    }

    char action[32];
    strncpy(action, action_item->valuestring, sizeof(action) - 1);
    action[sizeof(action) - 1] = '\0';

    int motor_speed_percent = -1;
    cJSON *speed_item = cJSON_GetObjectItemCaseSensitive(json, "speed");
    if (cJSON_IsNumber(speed_item))
    {
        motor_speed_percent = (int)speed_item->valuedouble;
        if (motor_speed_percent < 1) motor_speed_percent = 1;
        if (motor_speed_percent > 100) motor_speed_percent = 100;
    }

    cJSON_Delete(json);

    httpd_resp_set_type(req, "text/plain");

    if (strcmp(action, "reboot") == 0)
    {
        ESP_LOGI(TAG, "Action: reboot");
        httpd_resp_sendstr(req, "OK: rebooting");
        vTaskDelay(pdMS_TO_TICKS(500));
        esp_restart();
        return ESP_OK;
    } else if (strcmp(action, "enable_stressload") == 0) {
        ESP_LOGI(TAG, "Action: enable_stressload");
        stressloadcards = true;
        return httpd_resp_sendstr(req, "OK: stressload enabled");
    } else if (strcmp(action, "disable_stressload") == 0) {
        ESP_LOGI(TAG, "Action: disable_stressload");
        stressloadcards = false;
        return httpd_resp_sendstr(req, "OK: stressload disabled");
    } else if (strcmp(action, "sync_cards") == 0) {
        ESP_LOGI(TAG, "Action: sync_cards (lastSyncId=-1)");
        setLastSyncId(-1);
        return httpd_resp_sendstr(req, "OK: sync trigger");
        return ESP_OK;
    } else if (strcmp(action, "scan_wifi") == 0) {
        ESP_LOGI(TAG, "Action: scan_wifi");
        char *json = wifi_scan_to_json();
        if (json)
        {
            httpd_resp_set_type(req, "application/json");
            httpd_resp_sendstr(req, json);
            free(json);
        }
        else
        {
            httpd_resp_sendstr(req, "ERR: wifi scan failed");
        }
        return ESP_OK;
    } else if (strcmp(action, "send_card_demo") == 0) {
        ESP_LOGI(TAG, "Action: send_card_demo");
        uint64_t demo_card = 12345678ULL;
        bool ok = false;
        char tipo_habilitacion = 0;
        esp_err_t err = send_json_card(9, 1, demo_card, 1300, &ok, &tipo_habilitacion);
        if (err == ESP_OK)
        {
            char resp[128];
            snprintf(resp, sizeof(resp), "OK: card=%llu ok=%d tipo=%c", demo_card, ok, tipo_habilitacion);
            return httpd_resp_sendstr(req, resp);
        }
        else
        {
            char buf[128];
            snprintf(buf, sizeof(buf), "ERR: %s", esp_err_to_name(err));
            return httpd_resp_sendstr(req, buf);
        }
    } else if (strcmp(action, "wifi_reconnect") == 0) {
        ESP_LOGI(TAG, "Action: wifi_reconnect");
        esp_err_t err = wifi_sta_start();
        if (err == ESP_OK)
            return httpd_resp_sendstr(req, "OK: wifi reconnecting");
        else
        {
            char buf[128];
            snprintf(buf, sizeof(buf), "ERR: %s", esp_err_to_name(err));
            return httpd_resp_sendstr(req, buf);
        }
    } else if (strcmp(action, "dpp_bootstrap") == 0) {
        ESP_LOGI(TAG, "Action: dpp_bootstrap");
        esp_err_t err = dpp_trigger_bootstrap();
        if (err == ESP_OK)
            return httpd_resp_sendstr(req, "OK: dpp bootstrap triggered");
        else
        {
            char buf[128];
            snprintf(buf, sizeof(buf), "ERR: %s", esp_err_to_name(err));
            return httpd_resp_sendstr(req, buf);
        }
    } else if (strcmp(action, "ws_rebroadcast") == 0) {
        ESP_LOGI(TAG, "Action: ws_rebroadcast");
        ws_broadcast_wifi_status_last();
        return httpd_resp_sendstr(req, "OK: ws broadcast sent");
    } else if (strcmp(action, "format_fs") == 0) {
        ESP_LOGI(TAG, "Action: format_fs");
        fs_format();
        httpd_resp_sendstr(req, "OK: LittleFS formatted, device will reboot");
        vTaskDelay(pdMS_TO_TICKS(500));
        esp_restart();
        return ESP_OK;
    } else if (strcmp(action, "motor_fwd") == 0) {
        uint8_t speed = (motor_speed_percent > 0) ? (uint8_t)motor_speed_percent : 8;
        ESP_LOGI(TAG, "Action: motor_fwd speed=%u", speed);
        motor_set_speed(speed);
        move_fwd();
        return httpd_resp_sendstr(req, "OK: motor fwd");
    } else if (strcmp(action, "motor_bck") == 0) {
        uint8_t speed = (motor_speed_percent > 0) ? (uint8_t)motor_speed_percent : 8;
        ESP_LOGI(TAG, "Action: motor_bck speed=%u", speed);
        motor_set_speed(speed);
        move_bck();
        return httpd_resp_sendstr(req, "OK: motor bck");
    } else if (strcmp(action, "motor_stp") == 0) {
        ESP_LOGI(TAG, "Action: motor_stp");
        motor_stp();
        return httpd_resp_sendstr(req, "OK: motor stp");
    }
    ESP_LOGW(TAG, "Unknown action: %s", action);
    httpd_resp_sendstr(req, "ERR: unknown action");

    return ESP_FAIL;
}

static esp_err_t get_info(httpd_req_t *req)
{

    char wifi_ip[16] = {0};

    char eth_ip[16] = {0};
#if CONFIG_EXAMPLE_CONNECT_ETHERNET
    esp_netif_t *eth_netif = get_example_netif_from_desc(EXAMPLE_NETIF_DESC_ETH);
    if (eth_netif)
    {
        esp_netif_ip_info_t ip_info;
        if (esp_netif_get_ip_info(eth_netif, &ip_info) == ESP_OK)
        {
            snprintf(eth_ip, sizeof(eth_ip), IPSTR, IP2STR(&ip_info.ip));
        }
    }
#endif

    esp_netif_t *sta_netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (eth_netif)
    {
        esp_netif_ip_info_t ip_info;
        if (esp_netif_get_ip_info(sta_netif, &ip_info) == ESP_OK)
        {
            snprintf(wifi_ip, sizeof(wifi_ip), IPSTR, IP2STR(&ip_info.ip));
        }
    }

    uint32_t uptime_sec = (uint32_t)(esp_timer_get_time() / 1000000);

    cJSON *json = cJSON_CreateObject();
    if (!json)
    {
        httpd_resp_sendstr(req, "ERR: alloc json");
        return ESP_FAIL;
    }

    cJSON_AddNumberToObject(json, "device_id", g_config.device_id);
    cJSON_AddStringToObject(json, "wifi_ip", wifi_ip);
    cJSON_AddStringToObject(json, "eth_ip", eth_ip);
    cJSON_AddNumberToObject(json, "uptime_sec", uptime_sec);
    cJSON_AddBoolToObject(json, "is_barrier", IS_BARRIER);

    char *s = cJSON_PrintUnformatted(json);
    cJSON_Delete(json);
    if (!s)
    {
        httpd_resp_sendstr(req, "ERR: print json");
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, s);
    free(s);
    return ESP_OK;
}

static esp_err_t get_device_info(httpd_req_t *req)
{
    uint8_t mac[6];
    esp_efuse_mac_get_default(mac);

    char mac_str[18];
    sprintf(mac_str, "%02X:%02X:%02X:%02X:%02X:%02X",
            mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

    esp_chip_info_t chip_info;
    esp_chip_info(&chip_info);

    // heap_caps_print_heap_info
    uint32_t free_heap = esp_get_free_heap_size();
    uint32_t min_free_heap = esp_get_minimum_free_heap_size();
    uint32_t largest_free_heap = heap_caps_get_minimum_free_size(MALLOC_CAP_DEFAULT);
    // Tamaño de la flash

    uint32_t flash_size = 0;
    esp_flash_get_size(NULL, &flash_size);

#if CONFIG_ESPTOOLPY_FLASHFREQ_40M
    const char *flash_speed_str = "40M";
#elif CONFIG_ESPTOOLPY_FLASHFREQ_80M
    const char *flash_speed_str = "80M";
#elif CONFIG_ESPTOOLPY_FLASHFREQ_120M
    const char *flash_speed_str = "120M";
#else
    const char *flash_speed_str = "unknown";
#endif

#if CONFIG_ESPTOOLPY_FLASHMODE_QIO
    const char *flash_mode_str = "QIO";
#elif CONFIG_ESPTOOLPY_FLASHMODE_QOUT
    const char *flash_mode_str = "QOUT";
#elif CONFIG_ESPTOOLPY_FLASHMODE_DIO
    const char *flash_mode_str = "DIO";
#elif CONFIG_ESPTOOLPY_FLASHMODE_DOUT
    const char *flash_mode_str = "DOUT";
#else
    const char *flash_mode_str = "unknown";
#endif

    time_t now;
    time(&now);
    double system_time_ts = (double)now;
    double sntp_time_ts = 0;
    time_t rtc_now;
    double rtc_time_ts = 0;
    if (rtc_read_time(&rtc_now) == ESP_OK)
    {
        rtc_time_ts = (double)rtc_now;
    }

esp_reset_reason_t reset_reason = esp_reset_reason();

    char device_info_json[1024];
    snprintf(device_info_json, sizeof(device_info_json),
              "{\"mac\":\"%s\",\"chip_model\":\"%s\",\"chip_cores\":%d,\"chip_revision\":%d,\"sdk_version\":\"%s\",\"free_heap\":%lu,\"min_free_heap\":%lu,\"largest_free_heap\":%lu,\"flash_size\":%lu,\"flash_speed\":\"%s\",\"flash_mode\":\"%s\",\"rtc_time_ts\":%.0f,\"sntp_time_ts\":%.0f,\"system_time_ts\":%.0f,\"is_barrier\":%d,\"last_sync_id\":%lld,\"reset_reason\":%d}",
              mac_str,
              (chip_info.model == CHIP_ESP32) ? "ESP32" : (chip_info.model == CHIP_ESP32S2) ? "ESP32S2"
                                                      : (chip_info.model == CHIP_ESP32S3)   ? "ESP32S3"
                                                      : (chip_info.model == CHIP_ESP32C3)   ? "ESP32C3"
                                                      : (chip_info.model == CHIP_ESP32C2)   ? "ESP32C2"
                                                      : (chip_info.model == CHIP_ESP32C6)   ? "ESP32C6"
                                                                                            : "Unknown",
              chip_info.cores,
              chip_info.revision,
              esp_get_idf_version(),
              (unsigned long)free_heap,
              (unsigned long)min_free_heap,
              (unsigned long)largest_free_heap,
              (unsigned long)flash_size,
              flash_speed_str,
              flash_mode_str,
               rtc_time_ts,
               sntp_time_ts,
               system_time_ts,
               IS_BARRIER,
               (long long)getLastSyncId(),
               (int)reset_reason);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, device_info_json);
    return ESP_OK;
}

static esp_err_t ota_handler(httpd_req_t *req)
{
    size_t content_len = req->content_len;
    if (content_len == 0 || content_len > 4 * 1024 * 1024)
    {
        ESP_LOGE(TAG, "Invalid update bundle size: %u", (unsigned)content_len);
        httpd_resp_sendstr(req, "ERR: invalid update size");
        return ESP_FAIL;
    }

    uint8_t header[16];
    if (read_exact(req, header, sizeof(header)) != ESP_OK)
    {
        httpd_resp_sendstr(req, "ERR: update recv");
        return ESP_FAIL;
    }

    if (memcmp(header, UPDATE_BUNDLE_MAGIC, 4) != 0)
    {
        httpd_resp_sendstr(req, "ERR: invalid update bundle format");
        return ESP_FAIL;
    }

    uint32_t version = bundle_read_u32_le(header + 4);
    if (version != UPDATE_BUNDLE_VERSION)
    {
        httpd_resp_sendstr(req, "ERR: unsupported update bundle version");
        return ESP_FAIL;
    }

    uint32_t firmware_len = bundle_read_u32_le(header + 8);
    uint32_t web_bundle_len = bundle_read_u32_le(header + 12);
    if (firmware_len == 0 || web_bundle_len == 0)
    {
        httpd_resp_sendstr(req, "ERR: invalid update bundle layout");
        return ESP_FAIL;
    }

    const esp_partition_t *update_partition = esp_ota_get_next_update_partition(NULL);
    if (!update_partition)
    {
        ESP_LOGE(TAG, "No OTA partition available");
        httpd_resp_sendstr(req, "ERR: no ota partition");
        return ESP_FAIL;
    }

    if (firmware_len > update_partition->size)
    {
        ESP_LOGE(TAG, "Firmware image exceeds OTA partition size");
        httpd_resp_sendstr(req, "ERR: image too large");
        return ESP_FAIL;
    }

    esp_ota_handle_t update_handle = 0;
    esp_err_t err = esp_ota_begin(update_partition, OTA_SIZE_UNKNOWN, &update_handle);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "esp_ota_begin failed: %s", esp_err_to_name(err));
        httpd_resp_sendstr(req, "ERR: ota begin");
        return ESP_FAIL;
    }

    uint8_t buf[1024];
    size_t total = 0;
    size_t remaining = firmware_len;

    while (remaining > 0)
    {
        size_t chunk = (remaining > sizeof(buf)) ? sizeof(buf) : remaining;
        if (read_exact(req, buf, chunk) != ESP_OK)
        {
            esp_ota_abort(update_handle);
            httpd_resp_sendstr(req, "ERR: update recv");
            return ESP_FAIL;
        }

        err = esp_ota_write(update_handle, buf, chunk);
        if (err != ESP_OK)
        {
            ESP_LOGE(TAG, "esp_ota_write failed: %s", esp_err_to_name(err));
            esp_ota_abort(update_handle);
            httpd_resp_sendstr(req, "ERR: ota write");
            return ESP_FAIL;
        }

        remaining -= chunk;
        total += chunk;
    }

    err = esp_ota_end(update_handle);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "esp_ota_end failed: %s", esp_err_to_name(err));
        httpd_resp_sendstr(req, "ERR: ota end");
        return ESP_FAIL;
    }

    if (apply_web_bundle_stream(req, web_bundle_len) != ESP_OK)
    {
        return ESP_FAIL;
    }

    err = esp_ota_set_boot_partition(update_partition);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "esp_ota_set_boot_partition failed: %s", esp_err_to_name(err));
        httpd_resp_sendstr(req, "ERR: ota boot");
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "OTA image accepted, %u bytes", (unsigned)total);
    httpd_resp_sendstr(req, "OK: update prepared");
    vTaskDelay(pdMS_TO_TICKS(500));
    esp_restart();
    return ESP_OK;
}

static esp_err_t web_bundle_handler(httpd_req_t *req)
{
    size_t content_len = req->content_len;
    if (content_len == 0 || content_len > 512 * 1024)
    {
        ESP_LOGE(TAG, "Invalid bundle size: %u", (unsigned)content_len);
        httpd_resp_sendstr(req, "ERR: invalid bundle size");
        return ESP_FAIL;
    }

    esp_err_t err = apply_web_bundle_stream(req, content_len);
    if (err == ESP_OK)
    {
        httpd_resp_sendstr(req, "OK: web bundle updated");
    }
    return err;
}

void http_init(QueueHandle_t qh)
{
    ESP_LOGI(TAG, "Initializing HTTP server");
    httpd_handle_t s;

    event_queue = qh;

    httpd_config_t c = HTTPD_DEFAULT_CONFIG();
    c.uri_match_fn = httpd_uri_match_wildcard;

    c.max_open_sockets = 7;
    c.max_uri_handlers = 26;
    c.lru_purge_enable = true;

    c.stack_size = 8192;
    c.recv_wait_timeout = 10;
    c.send_wait_timeout = 10;

    ESP_LOGI(TAG, "Starting server on port: '%d'", c.server_port);
    if (httpd_start(&s, &c) == ESP_OK)
    {
        httpd_uri_t put_uri = {
            .uri = "/card",
            .method = HTTP_PUT,
            .handler = add_card};

        httpd_uri_t del_uri = {
            .uri = "/card",
            .method = HTTP_DELETE,
            .handler = del_card};

        httpd_uri_t cards_uri = {
            .uri = "/cards",
            .method = HTTP_GET,
            .handler = get_cards};

        httpd_uri_t logs_uri = {
            .uri = "/logs",
            .method = HTTP_GET,
            .handler = get_logs};

        httpd_uri_t cfg_uri = {
            .uri = "/config",
            .method = HTTP_POST,
            .handler = post_config};

        httpd_uri_t simulate_card_uri = {
            .uri = "/simulate",
            .method = HTTP_POST,
            .handler = simulate_card};

        httpd_uri_t get_cfg_uri = {
            .uri = "/config",
            .method = HTTP_GET,
            .handler = get_config};

        httpd_uri_t version_uri = {
            .uri = "/version",
            .method = HTTP_GET,
            .handler = get_version};

        httpd_uri_t ota_uri = {
            .uri = "/ota",
            .method = HTTP_POST,
            .handler = ota_handler};

        httpd_uri_t actions_uri = {
            .uri = "/actions",
            .method = HTTP_POST,
            .handler = actions_handler};

        httpd_uri_t bundle_uri = {
            .uri = "/storage",
            .method = HTTP_POST,
            .handler = web_bundle_handler};

        httpd_uri_t u1 = {.uri = "/", .method = HTTP_GET, .handler = static_file_handler};
        httpd_register_uri_handler(s, &u1);
        httpd_register_uri_handler(s, &put_uri);
        httpd_register_uri_handler(s, &del_uri);
        httpd_register_uri_handler(s, &logs_uri);
        httpd_register_uri_handler(s, &cards_uri);
        httpd_register_uri_handler(s, &cfg_uri);
        httpd_register_uri_handler(s, &get_cfg_uri);
        httpd_register_uri_handler(s, &version_uri);
        httpd_register_uri_handler(s, &ota_uri);
        httpd_register_uri_handler(s, &actions_uri);

        httpd_uri_t info_uri = {
            .uri = "/info",
            .method = HTTP_GET,
            .handler = get_info};
        httpd_register_uri_handler(s, &info_uri);

        httpd_uri_t device_info_uri = {
            .uri = "/device_info",
            .method = HTTP_GET,
            .handler = get_device_info};
        httpd_register_uri_handler(s, &device_info_uri);
        httpd_register_uri_handler(s, &bundle_uri);
        httpd_register_uri_handler(s, &simulate_card_uri);

        httpd_uri_t test_relay_uri = {
            .uri = "/test",
            .method = HTTP_POST,
            .handler = test_relay};
        httpd_register_uri_handler(s, &test_relay_uri);

        httpd_uri_t barrier_uri = {
            .uri = "/barrier",
            .method = HTTP_POST,
            .handler = simulate_barrier};
        httpd_register_uri_handler(s, &barrier_uri);

        httpd_uri_t get_barrier_cfg_uri = {
            .uri = "/barrier_config",
            .method = HTTP_GET,
            .handler = get_barrier_config};
        httpd_register_uri_handler(s, &get_barrier_cfg_uri);

        httpd_uri_t post_barrier_cfg_uri = {
            .uri = "/barrier_config",
            .method = HTTP_POST,
            .handler = post_barrier_config};
        httpd_register_uri_handler(s, &post_barrier_cfg_uri);

        httpd_uri_t dpp_bs_uri = {.uri = "/dpp/bootstrap", .method = HTTP_POST, .handler = dpp_bootstrap_handler};
        httpd_register_uri_handler(s, &dpp_bs_uri);

        httpd_uri_t wifi_conn_uri = {.uri = "/wifi/connect", .method = HTTP_POST, .handler = wifi_connect_handler};
        httpd_register_uri_handler(s, &wifi_conn_uri);

        httpd_uri_t wifi_cred_uri = {.uri = "/wifi/credentials", .method = HTTP_GET, .handler = wifi_credentials_handler};
        httpd_register_uri_handler(s, &wifi_cred_uri);

        httpd_uri_t wifi_clear_uri = {.uri = "/wifi/credentials", .method = HTTP_DELETE, .handler = wifi_clear_handler};
        httpd_register_uri_handler(s, &wifi_clear_uri);

        httpd_uri_t ws_uri = {
            .uri = "/ws",
            .method = HTTP_GET,
            .handler = ws_handler,
            .is_websocket = true};
        ESP_ERROR_CHECK(httpd_register_uri_handler(s, &ws_uri));

        httpd_uri_t static_files = {.uri = "/*", .method = HTTP_GET, .handler = static_file_handler};
        httpd_register_uri_handler(s, &static_files);

        ws_init(s);

        ESP_LOGI(TAG, "End Initializing HTTP server");
    }
    else
    {
        ESP_LOGE(TAG, "Failed to start HTTP server!");
    }
}
