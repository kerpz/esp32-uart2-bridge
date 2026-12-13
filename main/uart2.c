#include "driver/uart.h"
#include "driver/gpio.h"

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <errno.h>

#include "esp_log.h"

#include "webserver.h"
#include "nmea_parser.h"
#include "uart2.h"
#include "honda.h"

static const char *TAG = "uart2";

static int tcp_client_sock = -1;
static portMUX_TYPE tcp_client_mux = portMUX_INITIALIZER_UNLOCKED;

static int tcp_client_get(void)
{
  portENTER_CRITICAL(&tcp_client_mux);
  int sock = tcp_client_sock;
  portEXIT_CRITICAL(&tcp_client_mux);
  return sock;
}

static void tcp_client_set(int sock)
{
  portENTER_CRITICAL(&tcp_client_mux);
  tcp_client_sock = sock;
  portEXIT_CRITICAL(&tcp_client_mux);
}

void uart2_tcp_task(void *arg)
{
  int listen_sock, sock;
  struct sockaddr_in addr;

  listen_sock = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
  if (listen_sock < 0)
  {
    ESP_LOGE(TAG, "TCP bridge socket creation failed: errno=%d", errno);
    vTaskDelete(NULL);
    return;
  }

  addr.sin_family = AF_INET;
  addr.sin_port = htons(UART2_TCP_BRIDGE_PORT);
  addr.sin_addr.s_addr = INADDR_ANY;

  if (bind(listen_sock, (struct sockaddr *)&addr, sizeof(addr)) < 0)
  {
    ESP_LOGE(TAG, "TCP bridge bind failed: errno=%d", errno);
    close(listen_sock);
    vTaskDelete(NULL);
    return;
  }
  if (listen(listen_sock, 1) < 0)
  {
    ESP_LOGE(TAG, "TCP bridge listen failed: errno=%d", errno);
    close(listen_sock);
    vTaskDelete(NULL);
    return;
  }

  while (1)
  {
    sock = accept(listen_sock, NULL, NULL);
    if (sock < 0)
    {
      ESP_LOGW(TAG, "TCP accept failed: errno=%d", errno);
      vTaskDelay(pdMS_TO_TICKS(100));
      continue;
    }
    ESP_LOGI(TAG, "TCP client connected");

    tcp_client_set(sock);
#ifdef CONFIG_HONDA_ELM
    honda_session_t session = {0};
#endif

    while (1)
    {
      uint8_t buf[128];

      /* TCP -> UART */
      int len = recv(sock, buf, sizeof(buf), MSG_DONTWAIT);

      if (len > 0)
      {
#ifdef CONFIG_HONDA_ELM
        if (!honda_feed(&session, sock, buf, len)) break;
#else
        uart_write_bytes(UART_NUM_2, buf, len);
#endif
      }
      else if (len == 0)
      {
        break;
      }
      else if (errno != EAGAIN && errno != EWOULDBLOCK)
      {
        break;
      }

      vTaskDelay(pdMS_TO_TICKS(20));
    }

    close(sock);
    tcp_client_set(-1);

    ESP_LOGI(TAG, "TCP client disconnected");
  }
}

void uart2_task(void *arg)
{
  uint8_t buf[256];

  static char linebuf[256];
  static int linepos = 0;

  while (1)
  {
    int len = uart_read_bytes(
        UART_NUM_2,
        buf,
        sizeof(buf),
        pdMS_TO_TICKS(100));

    if (len > 0)
    {
      ws_broadcast((char *)buf, len);

      int tcp_sock = tcp_client_get();
      if (tcp_sock >= 0)
      {
        int sent = send(tcp_sock, buf, len, MSG_DONTWAIT);
        if (sent < 0 && errno != EAGAIN && errno != EWOULDBLOCK)
        {
          ESP_LOGW(TAG, "TCP client send failed, closing fd=%d", tcp_sock);
          close(tcp_sock);
          tcp_client_set(-1);
        }
      }

      // ESP_LOGI("GPS_RAW", "%.*s", len, buf);

      for (int i = 0; i < len; i++)
      {
        char c = buf[i];

        if (c == '\n' || c == '\r')
        {
          if (linepos > 0)
          {
            linebuf[linepos] = 0; // terminate line

            nmea_parse_line(linebuf);

            gps_data_t *g = gps_get_data();

            if (g->fix)
            {
              struct tm t = {0};

              if (strlen(g->utc_time) >= 6)
                sscanf(g->utc_time, "%2d%2d%2d",
                       &t.tm_hour,
                       &t.tm_min,
                       &t.tm_sec);

              int day, mon, year;
              if (strlen(g->utc_date) >= 6)
              {
                sscanf(g->utc_date, "%2d%2d%2d",
                       &day, &mon, &year);
                t.tm_mday = day;
                t.tm_mon = mon - 1;
                t.tm_year = year + 100; // 2000+
              }

              time_t epoch = mktime(&t);
              struct timeval now = {
                  .tv_sec = epoch,
                  .tv_usec = 0};
              settimeofday(&now, NULL);
            }

            /*
            ESP_LOGI("GPS_PARSED",
                     "UTC:%s Fix:%d Lat:%.6f Lon:%.6f Sat:%d Alt:%.1f",
                     g->utc_time,
                     g->fix,
                     g->latitude,
                     g->longitude,
                     g->satellites,
                     g->altitude);
                     */

            linepos = 0; // reset line buffer
          }
        }
        else
        {
          if (linepos < sizeof(linebuf) - 1)
            linebuf[linepos++] = c;
        }
      }
    }
  }
}

void uart2_start(void)
{
  uart_config_t uart_config = {
      .baud_rate = UART2_BAUD_RATE,
      .data_bits = UART_DATA_8_BITS,
      .parity = UART_PARITY_DISABLE,
      .stop_bits = UART_STOP_BITS_1,
      .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
      .source_clk = UART_SCLK_DEFAULT,
  };

  ESP_ERROR_CHECK(uart_driver_install(UART2_PORT, BUF_SIZE, BUF_SIZE, 0, NULL, 0));
  ESP_ERROR_CHECK(uart_param_config(UART2_PORT, &uart_config));
  ESP_ERROR_CHECK(uart_set_pin(UART2_PORT, UART2_TXD, UART2_RXD,
                               UART2_RTS, UART2_CTS));

#ifndef CONFIG_HONDA_ELM
  xTaskCreate(uart2_task, "uart2_task", 4096, NULL, 5, NULL);
#endif
  xTaskCreate(uart2_tcp_task, "uart2_tcp", 4096, NULL, 5, NULL);

  ESP_LOGI(TAG, "uart2 started");
}
