#include <stdint.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "freertos/event_groups.h"
#include "connect.h"
#include "wifi.h"
#include "log_store.h"
#include "time_sync.h"
#include "rtc.h"
#include "wiegand_local.h"
#include "esp_timer.h"
#include "beep.h"
#include "config.h"
#include "ws.h"
#include "barrier.h"
#include "nvs_flash.h"
#include "example_common_private.h"
#include "esp_http_client.h"
#include "esp_http_server.h"
#include "driver/gpio.h"
#include "esp_system.h"
#include "card_store.h"
#include "motor.h"

#ifndef PROJECT_VERSION
#define PROJECT_VERSION "dev"
#endif

static const char *TAG = "main";
EventGroupHandle_t s_ip_event_group;

/*
static const tone_t melody_ok[] = {
    {1200, 120, 30},
    {1600, 120, 30},
    {2000, 180, 60},
    {0, 50, 0}, // pause
    {1800, 250, 0}};
*/

static const tone_t mario[] = {
    {660, 100, 50},
    {660, 100, 150},
    {660, 100, 150},
    {510, 100, 50},
    {660, 100, 150},
    {770, 100, 300},
    {380, 100, 300},

    {510, 100, 200},
    {380, 100, 200},
    {320, 100, 200},

    {440, 100, 150},
    {480, 80, 100},
    {450, 100, 150},
    {430, 100, 150},
    {380, 100, 200},

    {660, 80, 100},
    {760, 50, 100},
    {860, 100, 150},
    {700, 80, 100},
    {760, 50, 100},
    {660, 80, 100},

    {520, 80, 100},
    {580, 80, 100},
    {480, 80, 200},
};

/*
static const tone_t darth_vader[] = {
    {440, 500, 100},
    {440, 500, 100},
    {440, 500, 100},

    {349, 350, 50},
    {523, 150, 100},

    {440, 500, 100},
    {349, 350, 50},
    {523, 150, 100},

    {440, 1000, 200},

    {659, 500, 100},
    {659, 500, 100},
    {659, 500, 100},

    {698, 350, 50},
    {523, 150, 100},

    {415, 500, 100},
    {349, 350, 50},
    {523, 150, 100},

    {440, 1000, 200},
};
*/
/*
static const tone_t access_denied[] = {
    {700, 120, 20},
    {500, 120, 20},
    {300, 250, 0},
};

static const tone_t access_granted[] = {
    {523, 80, 15},
    {659, 80, 15},
    {784, 80, 15},
    {1047, 220, 0},
};
*/

static const tone_t access_denied[] = {
    {900, 80, 15},
    {600, 80, 15},
    {350, 250, 0},
};

static const tone_t access_granted[] = {
    {523, 50, 10},
    {659, 50, 10},
    {784, 50, 10},
    {1047, 50, 10},
    {1319, 180, 0},
};

static const tone_t door_open_alarm[] = {
    {2000, 100, 50},
    {2000, 100, 50},
    {2000, 100, 700},
};

extern void fs_init();
extern void http_init(QueueHandle_t qh);
extern void log_store_init();
extern void ws_broadcast_card(uint64_t card, int64_t ts, int ok, char tipo_habilitacion, int64_t time_consuming, int port_id);
extern esp_err_t send_json(uint8_t event_id, uint8_t port_id, uint64_t value, uint32_t timeout);
extern esp_err_t send_json_card(uint8_t event_id, uint8_t port_id, uint64_t value, uint32_t timeout, bool *ok, char *tipo_habilitacion);
extern void ethernet_register_time_sync_task(TaskHandle_t task_handle);
extern esp_err_t get_card_list(bool force_full_sync);
void barrier_task(void *arg);
void log_input_task(void *arg);
void dispatch_log_event(uint8_t event_id, int port_id, uint64_t value, int64_t ts);
static void service_mode_task(void *arg);

typedef struct
{
    uint8_t event_id;
    uint8_t port_id;
    uint64_t value;
    int64_t ts;
    uint8_t send_retry;
} input_event_t;

static QueueHandle_t queue_cards;
static QueueHandle_t queue_remote_logs;

#define PENDING_LOG_MAX_RETRIES 10

void log_input_task(void *arg)
{
    esp_err_t err;
    ESP_LOGI(TAG, "log input task started");

    input_event_t qevt;

    uint32_t drained_count = 0;
    pending_log_load_and_drain(queue_remote_logs, &drained_count);
    if (drained_count > 0)
    {
        ESP_LOGI(TAG, "resumed %lu logs from pending.dat", (unsigned long)drained_count);
    }

while (1)
    {
        if (xQueueReceive(queue_remote_logs, &qevt, portMAX_DELAY) == pdTRUE)
        {
            input_event_t evt = {
                .event_id = qevt.event_id,
                .port_id = qevt.port_id,
                .value = qevt.value,
                .ts = qevt.ts,
                .send_retry = qevt.send_retry};


            // Check if we have IP connectivity before sending
            if ((xEventGroupGetBits(s_ip_event_group) & HAVE_IP) == 0)
            {
                err = ESP_ERR_INVALID_STATE;
            }
            else
            {
                err = send_json(evt.event_id, evt.port_id, evt.value, 1500);
            }

            if (err != ESP_OK && evt.event_id != 20)
            {
                evt.send_retry++;
                ESP_LOGW(TAG, "send_json failed (%s), requeueing event retry %d",
                         esp_err_to_name(err), evt.send_retry);

                if (evt.send_retry >= PENDING_LOG_MAX_RETRIES)
                {
                    ESP_LOGW(TAG, "max retries reached, persisting log to pending.dat");
                    pending_log_add(evt.event_id, evt.port_id, evt.value, evt.ts);
                    continue;
                }

                input_event_t retry = {
                    .event_id = evt.event_id,
                    .port_id = (uint8_t)evt.port_id,
                    .value = evt.value,
                    .ts = evt.ts,
                    .send_retry = evt.send_retry};
                if (xQueueSendToBack(queue_remote_logs, &retry, 0) != pdTRUE)
                {
                    ESP_LOGE(TAG, "Failed to requeue event");
                }

                vTaskDelay(pdMS_TO_TICKS(3000));
            }
        }
    }
}

void dispatch_log_event(uint8_t event_id, int port_id, uint64_t value, int64_t ts)
{
    log_add(event_id, port_id, value, ts);
    if (queue_remote_logs != NULL)
    {
        input_event_t evt = {
            .event_id = event_id,
            .port_id = (uint8_t)port_id,
            .value = value,
            .ts = ts};
        xQueueSendToBack(queue_remote_logs, &evt, 0);
    }
}

void worker(void *p)
{
    ESP_LOGI(TAG, "worker started");
    evt_t e; // Card and port event structure
    gpio_num_t port_buzzer_gpio;
    uint8_t event_id = 0;
    char tipo_habilitacion;
    bool ok = false;
    while (1)
    {
        if (xQueueReceive(queue_cards, &e, portMAX_DELAY))
        {
            int64_t t0 = esp_timer_get_time();

            if (e.port_id == 1)
            {
                port_buzzer_gpio = PORT1_BUZZER;
            }
            else
            {
                port_buzzer_gpio = PORT2_BUZZER;
            }

            uint64_t now;
            now = getTimeStamp(); // Get the current timestamp in microseconds since epoch
            tipo_habilitacion = 'X';
            //            if (g_config.url_n33bec[0] != 0)
            //            {

            //                res = send_json_card(9, e.port_id, e.card, 1300, &ok, &tipo_habilitacion);
            //                if (res == ESP_ERR_HTTP_FETCH_HEADER || res == ESP_ERR_HTTP_WRITE_DATA)
            //                    res = send_json_card(9, e.port_id, e.card, 1300, &ok, &tipo_habilitacion);
            //            }

            ok = card_mem_exists(e.card) ? 1 : 0;
            tipo_habilitacion = 'P';

            int64_t t1 = esp_timer_get_time();

            ESP_LOGW(TAG, "Respuesta de tarjeta: %d, tipo habilitacion %c,  en %lld us", ok, tipo_habilitacion, t1 - t0);

            if (ok)
            {
                ESP_LOGI(TAG, "worker: card=%llu exists, access granted", e.card);
                if (e.port_id == 1)
                {
                    pulse_output_by_relay(g_config.port1_relay_number, g_config.port1_relay_duration_ms);

                    if (tipo_habilitacion == 84)
                    {
                        pulse_output_by_relay(g_config.port1_relay2_number, g_config.port1_relay2_duration_ms);
                    }
                }
                else
                {
                    pulse_output_by_relay(g_config.port2_relay_number, g_config.port2_relay_duration_ms);
                    if (tipo_habilitacion == 84)
                    {
                        pulse_output_by_relay(g_config.port2_relay2_number, g_config.port2_relay2_duration_ms);
                    }
                }
                play_melody_async(port_buzzer_gpio, access_granted, sizeof(access_granted) / sizeof(tone_t), 1.3, 0);
                event_id = 10; // CARD PASS
            }
            else
            {
                event_id = 11; // CARD REJECT

                // ESP_LOGE(TAG,"worker: card=%llu does not exist, access denied", e.card);
                // heap_caps_check_integrity_all(true);
                play_melody_async(port_buzzer_gpio, access_denied, sizeof(access_denied) / sizeof(tone_t), 1.3, 0);
                // heap_caps_check_integrity_all(true);
            }
            // log_add(event_id, e.port_id, e.card, now);

            dispatch_log_event(event_id, e.port_id, e.card, now);

            ws_broadcast_card(e.card, now, ok, tipo_habilitacion, t1 - t0, e.port_id);
        }
    }
}

static void door_reader_task(void *arg)
{
    static const char *TAG = "door_reader";

    gpio_config_t io = {
        .pin_bit_mask =
            (1ULL << DOOR1_GPIO) |
            (1ULL << DOOR2_GPIO) |
            (1ULL << REX1_GPIO) |
            (1ULL << REX2_GPIO) |
            (1ULL << BAT_GPIO) |
            (1ULL << CAR_GPIO) |
            (1ULL << ALI_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE};

    gpio_config(&io);

    gpio_config_t io_out = {
        .pin_bit_mask = (1ULL << RELE3_GPIO) | (1ULL << RELE2_GPIO) | (1ULL << RELE1_GPIO),
        .mode = GPIO_MODE_INPUT_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE};
    gpio_config(&io_out);

    gpio_set_level(RELE1_GPIO, 0);
    gpio_set_level(RELE2_GPIO, 0);
    gpio_set_level(RELE3_GPIO, 0);

    int last_door1 = -1;
    int last_door2 = -1;
    int last_rex1 = -1;
    int last_rex2 = -1;
    int last_bat = -1;
    int last_car = -1;
    int last_ali = -1;
    int last_rele1 = -1;
    int last_rele2 = -1;
    int last_rele3 = -1;

    int64_t door1_open_since = 0;
    int64_t door2_open_since = 0;

    while (1)
    {
        int door1_raw = gpio_get_level(DOOR1_GPIO);
        int door2_raw = gpio_get_level(DOOR2_GPIO);
        int door1 = g_config.invert_door1 ? !door1_raw : door1_raw;
        int door2 = g_config.invert_door2 ? !door2_raw : door2_raw;
        int rex1 = gpio_get_level(REX1_GPIO);
        int rex2 = gpio_get_level(REX2_GPIO);
        int bat = gpio_get_level(BAT_GPIO);
        int car = gpio_get_level(CAR_GPIO);
        int ali = gpio_get_level(ALI_GPIO);
        int rele1 = gpio_get_level(RELE1_GPIO);
        int rele2 = gpio_get_level(RELE2_GPIO);
        int rele3 = gpio_get_level(RELE3_GPIO);

        if (door1 != last_door1 || door2 != last_door2 || rex1 != last_rex1 || rex2 != last_rex2 ||
            ali != last_ali ||
            rele1 != last_rele1 || rele2 != last_rele2 || rele3 != last_rele3)
        {
            ws_broadcast_io_status(door1, door2, rex1, rex2, ali, rele1, rele2, rele3);
        }

        if (door1 != last_door1)
        {
            ESP_LOGI(TAG, "Door1: %s", door1 ? "CLOSED" : "OPEN");
            dispatch_log_event(5, 1, door1, 0);
            if (!door1)
            {
                door1_open_since = esp_timer_get_time();
            }
            else
            {
                if (g_config.door_alarm_secs >0)
                    dispatch_log_event(7, 1, 0, 0);
                door1_open_since = 0;  //DOOR NORMAL
                play_melody_async(0, door_open_alarm, sizeof(door_open_alarm) / sizeof(tone_t), 1.0, g_config.door_open_alarm_buzzer_duration_secs);

            }
            last_door1 = door1;
        }

        if (door2 != last_door2)
        {
            ESP_LOGI(TAG, "Door2: %s", door2 ? "CLOSED" : "OPEN");
            dispatch_log_event(5, 2, door2, 0);
            if (door2==0)  //OPEN
            {
                door2_open_since = esp_timer_get_time();
            }
            else
            {
                if (g_config.door_alarm_secs >0)
                    dispatch_log_event(7, 2, 0, 0);  //DOOR2 NORMAL
                door2_open_since = 0;
                play_melody_async(0, door_open_alarm, sizeof(door_open_alarm) / sizeof(tone_t), 1.0, g_config.door_open_alarm_buzzer_duration_secs);
            }
            last_door2 = door2;
        }

        if (ali != last_ali)
        {
            ESP_LOGI(TAG, "Alimentacion: %s (%d)", ali ? "FALLA" : "OK", ali);
            dispatch_log_event(2, 0, ali, 0);
            last_ali = ali;
        }

        if (bat != last_bat)
        {
            ESP_LOGI(TAG, "Bateria: %s (%d)", bat ? "FALLA" : "OK", bat);
            last_bat = bat;
        }

        if (car != last_car)
        {
            ESP_LOGI(TAG, "Carga: %s (%d)", car ? "OK" : "FALLA", car);
            last_car = car;
        }

        if (rex1 != last_rex1)
        {
            if (!rex1)
            { // only trigger on transition to ACTIVE (0)
                pulse_output_by_relay(g_config.rex1_relay_number, g_config.rex1_relay_duration_ms);
                ESP_LOGI(TAG, "REX1 activated relay %d", g_config.rex1_relay_number);
            }
            dispatch_log_event(6, 1, rex1, 0);
            last_rex1 = rex1;
        }

        if (rex2 != last_rex2)
        {
            if (!rex2)
            { // only trigger on transition to ACTIVE (0)
                pulse_output_by_relay(g_config.rex2_relay_number, g_config.rex2_relay_duration_ms);
                ESP_LOGI(TAG, "REX2 activated relay %d", g_config.rex2_relay_number);
            }
            dispatch_log_event(6, 2, rex2, 0);
            last_rex2 = rex2;
        }

        last_rele1 = rele1;
        last_rele2 = rele2;
        last_rele3 = rele3;

        // Check door open alarm timeout
        if (door1==0 && door1_open_since > 0 && g_config.door_alarm_secs >0)
        {
            int64_t now_us = esp_timer_get_time();
            int64_t elapsed_ms = (now_us - door1_open_since) / 1000;
            if (elapsed_ms >= (int64_t)g_config.door_alarm_secs * 1000)
            {
                ESP_LOGW(TAG, "Door1 open for more than %u seconds, dispatching alarm", g_config.door_alarm_secs);
                dispatch_log_event(7, 1, 1, 0);  //Trigger ALARM
                door1_open_since = 0;

                play_melody_async(PORT1_BUZZER, door_open_alarm, sizeof(door_open_alarm) / sizeof(tone_t), 1.0, g_config.door_open_alarm_buzzer_duration_secs);
//                door1_alarm_sent = true;
            }
        }

        if (door2==0 && door2_open_since > 0 && g_config.door_alarm_secs >0)
        {
            int64_t now_us = esp_timer_get_time();
            int64_t elapsed_ms = (now_us - door2_open_since) / 1000;
            if (elapsed_ms >= (int64_t)g_config.door_alarm_secs * 1000)
            {
                ESP_LOGW(TAG, "Door2 open for more than %u seconds, dispatching alarm", g_config.door_alarm_secs);
                dispatch_log_event(7, 2, 1, 0);  //ARAM DOOR2 TRIGGER
                door2_open_since = 0;
                play_melody_async(PORT2_BUZZER, door_open_alarm, sizeof(door_open_alarm) / sizeof(tone_t), 1.0, g_config.door_open_alarm_buzzer_duration_secs);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(g_config.input_debounce_ms));
    }
}

void wait_for_valid_time(void)
{
    while (1)
    {
        if (isTimeNTP())
        {
            ESP_LOGI(TAG, "Time set via NTP");
            return;
        }

        if (rtc_app_init() != ESP_OK)
        {
            ESP_LOGE(TAG, "RTC missing");
            vTaskDelay(pdMS_TO_TICKS(5000));
            continue;
        }

        time_t rtc_now;
        if (rtc_read_time(&rtc_now) == ESP_OK)
        {
            struct tm *tm_info = gmtime(&rtc_now);

            if (tm_info != NULL && (tm_info->tm_year + 1900) >= 2026)
            {
                if (rtc_set_system_time() == ESP_OK)
                {
                    ESP_LOGI(TAG, "Time restored successfully from RTC");
                    return;
                }
            }
            else
            {
                ESP_LOGE(TAG, "Invalid date");
            }
        }
        else
        {
            ESP_LOGE(TAG, "Failed to read DS3231 registers");
        }
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
}

void time_sync_task(void *arg)
{
    xEventGroupWaitBits(s_ip_event_group, HAVE_IP, pdFALSE, pdFALSE, portMAX_DELAY);
    vTaskDelay(pdMS_TO_TICKS(10 * 1000));
    while (1)
    {

        if (fetch_and_store_time_in_nvs(NULL) == ESP_OK)
        {
            rtc_set_rtc_time();
        }
        vTaskDelay(pdMS_TO_TICKS(60 * 60 * 1000));
    }
}

static void keep_alive_task(void *arg)
{
    const char *TAG = "keep_alive";
    ESP_LOGI(TAG, "keep alive task started");

    ESP_LOGI(TAG, "waiting for network IP...");
    xEventGroupWaitBits(s_ip_event_group, HAVE_IP, pdFALSE, pdFALSE, portMAX_DELAY);
    ESP_LOGI(TAG, "got IP");

    play_melody_async(PORT1_BUZZER, mario, sizeof(mario) / sizeof(tone_t), 1.3, 0);

    input_event_t evt = {
        .event_id = 20,
        .port_id = 0,
        .value = 1,
        .ts = 0,
        .send_retry = 0};

    while (1)
    {
        uint32_t interval = g_config.keep_alive_secs;

        if (interval > 0)
        {
            xQueueSendToBack(queue_remote_logs, &evt, 0);
        }

        vTaskDelay(pdMS_TO_TICKS(interval > 0 ? interval * 1000 : 2000));
    }
}

static void service_mode_task(void *arg)
{
    /*
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << GPIO_NUM_0,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE};
    gpio_config(&io);
*/
    int waitsecs = 20;
    while (waitsecs-- > 0)
    {
        if (gpio_get_level(GPIO_NUM_0) == 0)
        {
            ESP_LOGW(TAG, "GPIO0 is LOW, enable WIFI SERVICE MODE ID %lu", g_config.device_id);
            wifi_stop();
            wifi_start_service_mode();
            break;
        }

        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    vTaskDelete(NULL);
}

static void card_sync_task(void *arg)
{
    ESP_LOGI(TAG, "waiting for network IP...");
    xEventGroupWaitBits(
        s_ip_event_group,
        HAVE_IP,
        pdFALSE,
        pdFALSE,
        portMAX_DELAY);

    ESP_LOGI(TAG, "got IP");
    if (card_store_is_empty())
        setLastSyncId(-1);
    while (1)
    {
        esp_err_t res = get_card_list(getLastSyncId() == -1 ? true : false);

        if (res != ESP_OK)
        {
            ESP_LOGW(TAG, "get_card_list failed: %s",
                     esp_err_to_name(res));
        }

        int64_t finished_at = esp_timer_get_time();

        while (1)
        {
            uint32_t interval = g_config.keep_alive_secs;
            if (interval == 0)
            {
                vTaskDelay(pdMS_TO_TICKS(2000));
                continue;
            }

            int64_t elapsed =
                (esp_timer_get_time() - finished_at) / 1000000LL;

            if (elapsed >= interval)
            {
                break;
            }

            vTaskDelay(pdMS_TO_TICKS(2000));
        }
    }
}

void app_main()
{
    init_led();
    set_led_color(0, 110, 110);

    // =====================================
    // Queue

    ESP_LOGI(TAG, "Creating input event queue");
    queue_remote_logs = xQueueCreate(64, sizeof(input_event_t));
    if (!queue_remote_logs)
    {
        ESP_LOGE(TAG, "Failed to create input event queue");
    }

    ESP_LOGI(TAG, "Creating card event queue");
    queue_cards = xQueueCreate(64, sizeof(evt_t));
    if (!queue_cards)
    {
        ESP_LOGE(TAG, "Failed to create card event queue");
        return;
    }

    s_ip_event_group = xEventGroupCreate();

    // =====================================

    ESP_LOGI(TAG, "app_main start");

    // ====================================
    // Initialize NVS
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    ESP_ERROR_CHECK(nvs_flash_init());
    fs_init();

    config_load(&g_config);
    barrier_config_load(&g_barrier_config);
    // ====================================

    // ====================================
    // RTC DS3231 configuration and initialization

    // ====================================

    //=========================================
    // Ethernet initialization

    // ESP_LOGI(TAG, "Initializing Ethernet");
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(ethernet_init());

    http_init(queue_cards);

    ESP_LOGI(TAG, "Initializing card store");
    card_store_init();

    ESP_LOGI(TAG, "Initializing log store");
    log_store_init();

    ESP_LOGI(TAG, "Creating update time task");
    if (xTaskCreate(time_sync_task, "time_sync_task", 4096, NULL, 5, NULL) != pdPASS)
    {
        ESP_LOGE(TAG, "Failed to create time_sync_task");
    }

    if (rtc_app_init() != ESP_OK)
    {
        ESP_LOGE(TAG, "RTC NOT WORKING");
    }

    if (wifi_init() != ESP_OK)
    {
        ESP_LOGE(TAG, "WiFi initialization failed");
    }

    if (xTaskCreate(service_mode_task, "service_mode", 2048, NULL, 3, NULL) != pdPASS)
    {
        ESP_LOGE(TAG, "Failed to create service_mode task");
    }


//    dpp_start();    //Si lo activo despues tira error cuando lo paro despues de obtener ip 

    if (wifi_sta_start() != ESP_OK)
    {
    }

    //=========================================
    // Wait for valid time from NTP or RTC

//#if !CONFIG_SKIP_WAIT_FOR_RTC
    wait_for_valid_time();
//#endif

    //=========================================

    // initialize_sntp();
    // rtc_sync_time_from_sntp();
    // rtc_set_system_time();

    //=========================================
    // REX and log configuration and initialization

    //=========================================

    //=========================================
    // Ports initialization
    // Init PORT 1  //BEEP 46  //LED 45
    wiegand_init(48, 47, 1, PORT1_BUZZER, queue_cards);

    // Init PORT 2  //BEEP 40  //LED 39

    wiegand_init(41, 42, 2, PORT2_BUZZER, queue_cards);

    //=========================================

    // ESP_ERROR_CHECK(example_ethernet_connect());
    // ESP_ERROR_CHECK(esp_register_shutdown_handler(&example_ethernet_shutdown));

    // fetch_and_store_time_in_nvs(NULL);
    // rtc_set_rtc_time();
    // rtc_set_system_time();

    //=========================================
    // HTTP and WebSocket server initialization

    //=========================================

    esp_reset_reason_t reason = esp_reset_reason();
    log_add(1, 0, reason, 0);
    ESP_LOGI(TAG, "app_main complete - version %s", PROJECT_VERSION);

    //=========================================
    // Creating Tasks

    ESP_LOGI(TAG, "Creating log input task");
    if (xTaskCreate(log_input_task, "log input task", 8192, NULL, 4, NULL) != pdPASS)
    {
        ESP_LOGE(TAG, "Failed to create log input task");
    }

    ESP_LOGI(TAG, "Creating worker task");
    if (xTaskCreate(worker, "worker", 8192, NULL, 5, NULL) != pdPASS)
    {
        ESP_LOGE(TAG, "Failed to create worker task");
    }

    if (IS_BARRIER)
    {
        ESP_LOGI(TAG, "Creating barrier task");
        if (xTaskCreate(barrier_task, "barrier_task", 4096, NULL, 5, NULL) != pdPASS)
        {
            ESP_LOGE(TAG, "Failed to create barrier task");
        }
    }
    else
    {

        ESP_LOGI(TAG, "Creating door reader task");
        if (xTaskCreate(door_reader_task, "door_reader_task", 4096, NULL, 5, NULL) != pdPASS)
        {
            ESP_LOGE(TAG, "Failed to create door reader task");
        }
    }

    uint32_t delay_ms = esp_random() % 3001; // 0..3000 ms
    vTaskDelay(pdMS_TO_TICKS(delay_ms));

    if (xTaskCreate(card_sync_task, "card_sync", 8192, NULL, 4, NULL) != pdPASS)
    {
        ESP_LOGE(TAG, "Failed to create card_sync task");
    }

    if (xTaskCreate(keep_alive_task, "keep_alive_task", 2048, NULL, 5, NULL) != pdPASS)
    {
        ESP_LOGE(TAG, "Failed to create keep_alive_task");
    }
    set_led_color(100, 100, 0);
}
