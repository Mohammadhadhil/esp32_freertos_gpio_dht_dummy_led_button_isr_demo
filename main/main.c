#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "driver/gpio.h"
#include "esp_log.h"

// --------------------- USER CONFIG ---------------------
#define LED_PIN         GPIO_NUM_2
#define BUTTON_PIN      GPIO_NUM_0
#define DHT_PIN         GPIO_NUM_4      // (for real DHT, use a driver library)

static const char *TAG = "RTOS_DEMO";

// RTOS handles
static TaskHandle_t sensorTaskHandle = NULL;
static TaskHandle_t uartTaskHandle   = NULL;
static TaskHandle_t ledTaskHandle    = NULL;

// Queue for button ISR -> LED task
static QueueHandle_t buttonQueue;

// Mutex to protect shared data
static SemaphoreHandle_t dataMutex;

// Shared sensor data (dummy values here)
float temperature = 0.0f;
float humidity    = 0.0f;

// Override flag
volatile bool ledOverrideActive = false;

// --------------------- ISR ---------------------
static void IRAM_ATTR button_isr_handler(void *arg)
{
    int msg = 1;
    xQueueSendFromISR(buttonQueue, &msg, NULL);
}

// --------------------- SENSOR TASK ---------------------
static void sensor_task(void *pvParams)
{
    while (1)
    {
        float t = 25.0 + (rand() % 5);   // dummy value
        float h = 60.0 + (rand() % 5);   // dummy value

        xSemaphoreTake(dataMutex, portMAX_DELAY);
        temperature = t;
        humidity    = h;
        xSemaphoreGive(dataMutex);

        vTaskDelay(pdMS_TO_TICKS(2000));
    }
}

// --------------------- UART TASK ---------------------
static void uart_task(void *pvParams)
{
    while (1)
    {
        if (ledOverrideActive) {
            printf("LED ON for 5 seconds");
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;   // Skip normal printing
        }

        // Normal temperature print
        xSemaphoreTake(dataMutex, portMAX_DELAY);
        float t = temperature;
        float h = humidity;
        xSemaphoreGive(dataMutex);

        printf("Temperature: %.2f°C | Humidity: %.2f%%", t, h);

        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

// --------------------- LED TASK ---------------------
static void led_task(void *pvParams)
{
    int msg;
    gpio_set_direction(LED_PIN, GPIO_MODE_OUTPUT);

    bool ledState = false;  // Track LED state in software

    while (1)
    {
        if (xQueueReceive(buttonQueue, &msg, 0) == pdTRUE)
        {
            ESP_LOGI(TAG, "Button Pressed -> LED override for 5 seconds");

            ledOverrideActive = true;

            // LED ON during override
            gpio_set_level(LED_PIN, 1);
            ledState = true;

            vTaskDelay(pdMS_TO_TICKS(5000));

            ledOverrideActive = false;
            ESP_LOGI(TAG, "Override ended -> Normal tasks will resume");
        }

        if (!ledOverrideActive)
        {
            ledState = !ledState;                    // Toggle internal flag
            gpio_set_level(LED_PIN, ledState);       // Update GPIO
            vTaskDelay(pdMS_TO_TICKS(1000));         // Slower toggle for visibility
        }
        else
        {
            vTaskDelay(pdMS_TO_TICKS(100));          // Small delay when overridden
        }
    }
}

// --------------------- SETUP (app_main) ---------------------
void app_main(void)
{
    ESP_LOGI(TAG, "Starting RTOS Demo");

    // Create mutex
    dataMutex = xSemaphoreCreateMutex();

    // Create ISR queue
    buttonQueue = xQueueCreate(10, sizeof(int));

    // Configure button pin
    gpio_config_t btn_conf = {
        .intr_type    = GPIO_INTR_NEGEDGE,   // falling edge
        .mode         = GPIO_MODE_INPUT,
        .pull_up_en   = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .pin_bit_mask = (1ULL << BUTTON_PIN)
    };
    gpio_config(&btn_conf);

    // Install ISR service
    gpio_install_isr_service(0);
    gpio_isr_handler_add(BUTTON_PIN, button_isr_handler, NULL);

    // Create tasks
    xTaskCreate(sensor_task, "Sensor Task", 4096, NULL, 3, &sensorTaskHandle);
    xTaskCreate(uart_task,   "UART Task",   4096, NULL, 2, &uartTaskHandle);
    xTaskCreate(led_task,    "LED Task",    4096, NULL, 1, &ledTaskHandle);
}