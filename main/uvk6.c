#include "uvk6.h"
#include "uvk6_protocol.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define RADIO_PORT UART_NUM_1
#define RADIO_TX 25
#define RADIO_RX 32

static void uvk6_probe(void *arg)
{
    (void)arg;
    uint8_t request[16], reply[48];
    char version[17];
    uvk6_version_request(request,esp_random());
    uart_flush_input(RADIO_PORT);
    int sent=uart_write_bytes(RADIO_PORT,request,sizeof(request));
    int n=0;
    if (sent == (int)sizeof(request)) {
        TickType_t start=xTaskGetTickCount();
        TickType_t timeout=pdMS_TO_TICKS(1000);
        while (n < (int)sizeof(reply) && xTaskGetTickCount()-start < timeout) {
            int got=uart_read_bytes(RADIO_PORT,reply+n,sizeof(reply)-n,pdMS_TO_TICKS(20));
            if (got<0) break;
            n+=got;
        }
    }
    if (uvk6_version_reply(reply,n,version)==0)
        ESP_LOGI("uvk6","Radio firmware: %s",version);
    else
        ESP_LOGW("uvk6","No valid version reply (%d bytes)",n);
    uart_driver_delete(RADIO_PORT);
    vTaskDelete(NULL);
}
void uvk6_start(void)
{
    uart_config_t config={
        .baud_rate=38400,.data_bits=UART_DATA_8_BITS,
        .parity=UART_PARITY_DISABLE,.stop_bits=UART_STOP_BITS_1,
        .flow_ctrl=UART_HW_FLOWCTRL_DISABLE,.source_clk=UART_SCLK_DEFAULT
    };
    esp_err_t err=uart_driver_install(RADIO_PORT,512,0,0,NULL,0);
    if (err!=ESP_OK) { ESP_LOGE("uvk6","UART install failed: %s",esp_err_to_name(err)); return; }
    err=uart_param_config(RADIO_PORT,&config);
    if (err==ESP_OK) err=uart_set_pin(RADIO_PORT,RADIO_TX,RADIO_RX,UART_PIN_NO_CHANGE,UART_PIN_NO_CHANGE);
    if (err!=ESP_OK || xTaskCreate(uvk6_probe,"uvk6_probe",3072,NULL,4,NULL)!=pdPASS) {
        ESP_LOGE("uvk6","UART probe initialization failed");
        uart_driver_delete(RADIO_PORT);
    }
}
