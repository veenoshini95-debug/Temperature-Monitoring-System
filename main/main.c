/* main.c
   AC Monitoring with DHT11 and 4 LEDs + shutdown behavior
   - DHT11 on GPIO2
   - LED Blue (LED1) -> GPIO7  : temp >= 32°C
   - LED Yellow (LED2) -> GPIO8: temp <= 28°C
   - LED White (LED3) -> GPIO9 : temp between 28°C and 32°C
   - LED Red (LED4) -> GPIO10  : shutdown (button)
   - Shutdown button -> GPIO20 (active-low)
   - Passive buzzer -> GPIO3 (LEDC PWM), beep 5x on shutdown
   - FreeRTOS tasks: sensor, control, safety
*/

#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/event_groups.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "esp_err.h"
#include "dht.h"

static const char *TAG = "ac_monitor_4led_buzz3";

/* Pin definitions */
#define DHT_GPIO                 GPIO_NUM_2
#define DHT_TYPE                 DHT_TYPE_DHT11

#define LED_BLUE_GPIO            GPIO_NUM_7
#define LED_YELLOW_GPIO          GPIO_NUM_8
#define LED_WHITE_GPIO           GPIO_NUM_9
#define LED_RED_GPIO             GPIO_NUM_10

#define BUTTON_GPIO              GPIO_NUM_20
#define BUZZER_GPIO              GPIO_NUM_3   

/* LEDC (PWM) config for buzzer */
#define BUZZER_LEDC_SPEED_MODE   LEDC_LOW_SPEED_MODE
#define BUZZER_LEDC_CHANNEL      LEDC_CHANNEL_0
#define BUZZER_LEDC_TIMER        LEDC_TIMER_0
#define BUZZER_FREQ_HZ           2000
#define BUZZER_DUTY              4096   // ~50% duty for 13-bit resolution

/* FreeRTOS objects */
static QueueHandle_t sensor_queue = NULL;     
static EventGroupHandle_t evt_group = NULL;

/* Event bits */
#define SHUTDOWN_EVENT_BIT       (1 << 0)

/* Temperature thresholds */
#define HIGH_THRESHOLD_C         32.0f   
#define LOW_THRESHOLD_C          28.0f  

/* Forward declarations */
static void buzzer_init(void);
static void buzzer_on(void);
static void buzzer_off(void);
static void buzzer_beep_5_times(void);

/* Buzzer setup */
static void buzzer_init(void)
{
    ledc_timer_config_t ledc_timer = {
        .speed_mode       = BUZZER_LEDC_SPEED_MODE,
        .duty_resolution  = LEDC_TIMER_13_BIT,
        .timer_num        = BUZZER_LEDC_TIMER,
        .freq_hz          = BUZZER_FREQ_HZ,
        .clk_cfg          = LEDC_AUTO_CLK
    };
    ESP_ERROR_CHECK(ledc_timer_config(&ledc_timer));

    ledc_channel_config_t ledc_channel = {
        .gpio_num       = BUZZER_GPIO,
        .speed_mode     = BUZZER_LEDC_SPEED_MODE,
        .channel        = BUZZER_LEDC_CHANNEL,
        .intr_type      = LEDC_INTR_DISABLE,
        .timer_sel      = BUZZER_LEDC_TIMER,
        .duty           = 0,
        .hpoint         = 0
    };
    ESP_ERROR_CHECK(ledc_channel_config(&ledc_channel));
    ESP_LOGI(TAG, "Buzzer (LEDC) initialized on GPIO%d", BUZZER_GPIO);
}

static void buzzer_on(void)
{
    ESP_ERROR_CHECK(ledc_set_duty(BUZZER_LEDC_SPEED_MODE, BUZZER_LEDC_CHANNEL, BUZZER_DUTY));
    ESP_ERROR_CHECK(ledc_update_duty(BUZZER_LEDC_SPEED_MODE, BUZZER_LEDC_CHANNEL));
}
static void buzzer_off(void)
{
    ESP_ERROR_CHECK(ledc_set_duty(BUZZER_LEDC_SPEED_MODE, BUZZER_LEDC_CHANNEL, 0));
    ESP_ERROR_CHECK(ledc_update_duty(BUZZER_LEDC_SPEED_MODE, BUZZER_LEDC_CHANNEL));
}

/* Beep 5 times */
static void buzzer_beep_5_times(void)
{
    const TickType_t on_ticks = pdMS_TO_TICKS(200);
    const TickType_t off_ticks = pdMS_TO_TICKS(200);

    for (int i = 0; i < 5; ++i) {
        buzzer_on();
        vTaskDelay(on_ticks);
        buzzer_off();
        if (i < 4) vTaskDelay(off_ticks);
    }
}

/* Button ISR */
static void IRAM_ATTR button_isr_handler(void *arg)
{
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    xEventGroupSetBitsFromISR(evt_group, SHUTDOWN_EVENT_BIT, &xHigherPriorityTaskWoken);
    if (xHigherPriorityTaskWoken) portYIELD_FROM_ISR();
}

/* Safety task */
static void safety_task(void *pv)
{
    const TickType_t debounce_ticks = pdMS_TO_TICKS(500);

    while (1) {
        EventBits_t bits = xEventGroupWaitBits(evt_group,
                                               SHUTDOWN_EVENT_BIT,
                                               pdTRUE,    // clear on exit
                                               pdFALSE,
                                               portMAX_DELAY);
        if (bits & SHUTDOWN_EVENT_BIT) {
            // debounce delay
            vTaskDelay(debounce_ticks);

            ESP_LOGW(TAG, "SHUTDOWN triggered: RED ON, other LEDs OFF, buzzer beep 5x");

            // Turn off other LEDs
            gpio_set_level(LED_BLUE_GPIO, 0);
            gpio_set_level(LED_YELLOW_GPIO, 0);
            gpio_set_level(LED_WHITE_GPIO, 0);

            // Turn on RED LED
            gpio_set_level(LED_RED_GPIO, 1);

            // Sound buzzer 5 times
            buzzer_beep_5_times();

            // Placeholder: publish shutdown event to RainMaker / send push notification
            ESP_LOGI(TAG, "Placeholder: report shutdown to cloud and send notification");
            // NOTE: RED remains ON until manual/cloud reset (design choice). Change if you want auto-clear.
        }
    }
}

/* Sensor task */
static void sensor_task(void *pv)
{
    const TickType_t sample_delay = pdMS_TO_TICKS(2000);
    float temperature = 0.0f;
    float humidity = 0.0f;

    while (1) {
        esp_err_t ret = dht_read_float_data(DHT_TYPE, DHT_GPIO, &humidity, &temperature);
        if (ret == ESP_OK) {
            ESP_LOGI(TAG, "DHT read OK -> Temp: %.2f C  Hum: %.2f %%", temperature, humidity);
            xQueueSend(sensor_queue, &temperature, 0);

            // Placeholder: publish temperature/humidity to RainMaker
            // rm_publish_temperature(temperature);
        } else {
            ESP_LOGW(TAG, "DHT read failed: %s", esp_err_to_name(ret));
        }
        vTaskDelay(sample_delay);
    }
}

/* Control task */
static void control_task(void *pv)
{
    float temp = 0.0f;

    // Ensure LEDs are off at startup
    gpio_set_level(LED_BLUE_GPIO, 0);
    gpio_set_level(LED_YELLOW_GPIO, 0);
    gpio_set_level(LED_WHITE_GPIO, 0);
    gpio_set_level(LED_RED_GPIO, 0);

    while (1) {
        if (xQueueReceive(sensor_queue, &temp, portMAX_DELAY) == pdTRUE) {
            // If RED (shutdown) is active, skip auto control
            if (gpio_get_level(LED_RED_GPIO)) {
                ESP_LOGI(TAG, "Shutdown override active - skipping auto LED control");
                continue;
            }

            // Normal auto-control
            if (temp >= HIGH_THRESHOLD_C) {
                // BLUE ON
                gpio_set_level(LED_BLUE_GPIO, 1);
                gpio_set_level(LED_YELLOW_GPIO, 0);
                gpio_set_level(LED_WHITE_GPIO, 0);
                gpio_set_level(LED_RED_GPIO, 0);
                ESP_LOGI(TAG, "Temp %.2f°C >= %.2f°C -> BLUE ON", temp, HIGH_THRESHOLD_C);
            } else if (temp <= LOW_THRESHOLD_C) {
                // YELLOW ON
                gpio_set_level(LED_BLUE_GPIO, 0);
                gpio_set_level(LED_YELLOW_GPIO, 1);
                gpio_set_level(LED_WHITE_GPIO, 0);
                gpio_set_level(LED_RED_GPIO, 0);
                ESP_LOGI(TAG, "Temp %.2f°C <= %.2f°C -> YELLOW ON", temp, LOW_THRESHOLD_C);
            } else {
                // WHITE ON (28 < temp < 32)
                gpio_set_level(LED_BLUE_GPIO, 0);
                gpio_set_level(LED_YELLOW_GPIO, 0);
                gpio_set_level(LED_WHITE_GPIO, 1);
                gpio_set_level(LED_RED_GPIO, 0);
                ESP_LOGI(TAG, "Temp %.2f°C in range -> WHITE ON", temp);
            }
        
        }
    }
}

/* Init GPIOs */
static void hardware_init(void)
{
    // Configure LED pins as outputs
    gpio_config_t out_conf = {
        .pin_bit_mask = (1ULL << LED_BLUE_GPIO) |
                        (1ULL << LED_YELLOW_GPIO) |
                        (1ULL << LED_WHITE_GPIO) |
                        (1ULL << LED_RED_GPIO),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    ESP_ERROR_CHECK(gpio_config(&out_conf));

    // Set initial LED states (all off)
    gpio_set_level(LED_BLUE_GPIO, 0);
    gpio_set_level(LED_YELLOW_GPIO, 0);
    gpio_set_level(LED_WHITE_GPIO, 0);
    gpio_set_level(LED_RED_GPIO, 0);

    // Configure button as input with internal pull-up, falling edge interrupt
    gpio_config_t btn_conf = {
        .pin_bit_mask = (1ULL << BUTTON_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_NEGEDGE
    };
    ESP_ERROR_CHECK(gpio_config(&btn_conf));

    // Install ISR service and add handler
    gpio_install_isr_service(0);
    gpio_isr_handler_add(BUTTON_GPIO, button_isr_handler, NULL);

    ESP_LOGI(TAG, "Hardware init done (LEDs, button). Buzzer on GPIO%d", BUZZER_GPIO);
}

/* Application entry */
void app_main(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    ESP_LOGI(TAG, "AC Monitor (4 LEDs) starting - DHT11 on GPIO%d, Buzzer on GPIO%d", DHT_GPIO, BUZZER_GPIO);

    // Create queue & event group
    sensor_queue = xQueueCreate(10, sizeof(float));
    evt_group = xEventGroupCreate();

    // Initialize hardware & buzzer
    hardware_init();
    buzzer_init();

    // Create tasks
    xTaskCreate(sensor_task, "sensor_task", 4096, NULL, 5, NULL);
    xTaskCreate(control_task, "control_task", 4096, NULL, 5, NULL);
    xTaskCreate(safety_task, "safety_task", 4096, NULL, 6, NULL);

    // Placeholder: initialize Wi-Fi + RainMaker provisioning and register callbacks
    ESP_LOGI(TAG, "Placeholder: init Wi-Fi and RainMaker here (provisioning, attributes, OTA, push notifications).");
}