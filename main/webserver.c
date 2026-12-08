#include <stdio.h>
#include <string.h>
#include <time.h>

#include "cJSON.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_system.h"
#include "esp_chip_info.h"
#include "nvs_flash.h"
#include "esp_flash.h"

#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_wifi.h"

#include "esp_http_server.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_event.h"

#include "esp_log.h"

#include "storage.h"
#include "network.h"

#include "html.h"
#include "webserver.h"

static const char *TAG = "webserver";

typedef struct
{
  httpd_handle_t server;
  int clients[MAX_WS_CLIENTS];
  int count;
  SemaphoreHandle_t lock;
} ws_manager_t;

static ws_manager_t ws_mgr;

static void add_text_element(cJSON *arr,
                             const char *label,
                             const char *name,
                             const char *value)
{
  cJSON *obj = cJSON_CreateObject();
  cJSON_AddStringToObject(obj, "type", "text");
  cJSON_AddStringToObject(obj, "label", label);
  cJSON_AddStringToObject(obj, "name", name);
  cJSON_AddStringToObject(obj, "value", value);
  cJSON_AddStringToObject(obj, "attrib", "disabled");
  cJSON_AddItemToArray(arr, obj);
}

static void json_add_select(cJSON *elements,
                            const char *name,
                            const char *label,
                            int value)
{
  cJSON *sel = cJSON_CreateObject();

  cJSON_AddStringToObject(sel, "type", "select");
  cJSON_AddStringToObject(sel, "label", label);
  cJSON_AddStringToObject(sel, "name", name);

  cJSON_AddStringToObject(sel, "value", value ? "1" : "0");

  cJSON *opts = cJSON_CreateArray();

  cJSON *opt0 = cJSON_CreateArray();
  cJSON_AddItemToArray(opt0, cJSON_CreateString("0"));
  cJSON_AddItemToArray(opt0, cJSON_CreateString("Disabled"));
  cJSON_AddItemToArray(opts, opt0);

  cJSON *opt1 = cJSON_CreateArray();
  cJSON_AddItemToArray(opt1, cJSON_CreateString("1"));
  cJSON_AddItemToArray(opt1, cJSON_CreateString("Enabled"));
  cJSON_AddItemToArray(opts, opt1);

  cJSON_AddItemToObject(sel, "options", opts);
  cJSON_AddItemToArray(elements, sel);
}

static void json_copy_str(cJSON *doc,
                          const char *key,
                          char *dst,
                          size_t maxlen)
{
  cJSON *it = cJSON_GetObjectItem(doc, key);
  if (cJSON_IsString(it) && it->valuestring)
  {
    strncpy(dst, it->valuestring, maxlen - 1);
    dst[maxlen - 1] = '\0';
  }
}

static uint8_t json_get_enabled(cJSON *doc, const char *key, uint8_t fallback)
{
  cJSON *item = cJSON_GetObjectItem(doc, key);
  if (cJSON_IsString(item) && item->valuestring)
    return strcmp(item->valuestring, "1") == 0 ? 1 : 0;
  if (cJSON_IsNumber(item))
    return item->valueint != 0 ? 1 : 0;
  if (cJSON_IsBool(item))
    return cJSON_IsTrue(item) ? 1 : 0;
  return fallback;
}

static esp_err_t index_handler(httpd_req_t *req)
{
  httpd_resp_set_hdr(req, "Cache-Control", "no-store, no-cache, must-revalidate");
  httpd_resp_set_type(req, "text/html");
  httpd_resp_sendstr(req, INDEX_HTML);
  return ESP_OK;
}

static esp_err_t system_handler(httpd_req_t *req)
{
  uint8_t expand_system = 0;
  uint8_t expand_wifiap = 1;
  uint8_t expand_wifista = 1;
  uint8_t expand_command = 1;

  // uint8_t timezone = 8;
  // time_t epoch = 1700000000; // fixed epoch for demo

  int total_len = req->content_len;
  char *buf = malloc(total_len + 1);
  if (!buf)
    return ESP_FAIL;

  int recv_len = httpd_req_recv(req, buf, total_len);
  if (recv_len <= 0)
  {
    free(buf);
    return ESP_FAIL;
  }
  buf[recv_len] = 0;

  if (strcmp(buf, "{}") != 0)
  {
    cJSON *doc = cJSON_Parse(buf);
    if (doc)
    {
      cJSON *item;

      item = cJSON_GetObjectItem(doc, "expand_system");
      if (item)
        expand_system = item->valueint;

      item = cJSON_GetObjectItem(doc, "expand_wifiap");
      if (item)
        expand_wifiap = item->valueint;

      item = cJSON_GetObjectItem(doc, "expand_wifista");
      if (item)
        expand_wifista = item->valueint;

      item = cJSON_GetObjectItem(doc, "expand_command");
      if (item)
        expand_command = item->valueint;

      item = cJSON_GetObjectItem(doc, "reboot");
      if (item)
        esp_restart();

      cJSON_Delete(doc);
    }
  }

  free(buf);

  char datetime[20];
  struct tm timeinfo = {0};
  // time_t now = epoch + (timezone * 3600);
  // gmtime_r(&t_epoch, &now);
  time_t now = 0;
  time(&now);
  localtime_r(&now, &timeinfo);
  strftime(datetime, sizeof(datetime), "%Y-%m-%d %H:%M:%S", &timeinfo);

  uint32_t free_heap = esp_get_free_heap_size();

  uint32_t flash_size = 0;
  esp_flash_get_size(NULL, &flash_size);

  esp_chip_info_t chip_info;
  esp_chip_info(&chip_info);

  char chip_str[32];
  sprintf(chip_str, "ESP32 rev%d", chip_info.revision);

  char heap_str[16];
  sprintf(heap_str, "%lu", free_heap);

  char flash_str[16];
  sprintf(flash_str, "%lu", flash_size);

  uint8_t mac_sta[6], mac_ap[6];
  esp_wifi_get_mac(WIFI_IF_STA, mac_sta);
  esp_wifi_get_mac(WIFI_IF_AP, mac_ap);

  char sta_mac[18], ap_mac[18];
  sprintf(sta_mac, "%02X:%02X:%02X:%02X:%02X:%02X",
          mac_sta[0], mac_sta[1], mac_sta[2],
          mac_sta[3], mac_sta[4], mac_sta[5]);

  sprintf(ap_mac, "%02X:%02X:%02X:%02X:%02X:%02X",
          mac_ap[0], mac_ap[1], mac_ap[2],
          mac_ap[3], mac_ap[4], mac_ap[5]);

  esp_netif_ip_info_t ip_sta, ip_ap;
  esp_netif_get_ip_info(sta_netif, &ip_sta);
  esp_netif_get_ip_info(ap_netif, &ip_ap);

  char sta_ip[16], ap_ip[16];
  sprintf(sta_ip, IPSTR, IP2STR(&ip_sta.ip));
  sprintf(ap_ip, IPSTR, IP2STR(&ip_ap.ip));

  wifi_sta_list_t sta_list;
  esp_wifi_ap_get_sta_list(&sta_list);

  char sta_count_str[8];
  sprintf(sta_count_str, "%d", sta_list.num);

  wifi_config_t wifi_cfg;

  cJSON *root = cJSON_CreateArray();

  cJSON *sys_section = cJSON_CreateObject();
  cJSON_AddStringToObject(sys_section, "label", "System");
  cJSON_AddStringToObject(sys_section, "name", "expand_system");
  cJSON_AddNumberToObject(sys_section, "value", expand_system);

  cJSON *sys_elements = cJSON_CreateArray();
  add_text_element(sys_elements, "Chip ID", "chip_id", chip_str);
  add_text_element(sys_elements, "Free Heap", "free_heap", heap_str);
  add_text_element(sys_elements, "Flash Size", "flash_size", flash_str);
  add_text_element(sys_elements, "App Code", "app_code", APPCODE);
  add_text_element(sys_elements, "System Date", "sys_date", datetime);

  cJSON_AddItemToObject(sys_section, "elements", sys_elements);
  cJSON_AddItemToArray(root, sys_section);

  cJSON *ap_section = cJSON_CreateObject();
  cJSON_AddStringToObject(ap_section, "label", "Wifi AP");
  cJSON_AddStringToObject(ap_section, "name", "expand_wifiap");
  cJSON_AddNumberToObject(ap_section, "value", expand_wifiap);

  esp_wifi_get_config(WIFI_IF_AP, &wifi_cfg);
  cJSON *ap_elements = cJSON_CreateArray();
  add_text_element(ap_elements, "AP MAC", "ap_mac", ap_mac);
  add_text_element(ap_elements, "AP Address", "ap_address", ap_ip);
  add_text_element(ap_elements, "AP SSID", "ap_ssid", (char *)wifi_cfg.ap.ssid);
  add_text_element(ap_elements, "Connected Devices", "connected_devices", sta_count_str);

  cJSON_AddItemToObject(ap_section, "elements", ap_elements);
  cJSON_AddItemToArray(root, ap_section);

  cJSON *sta_section = cJSON_CreateObject();
  cJSON_AddStringToObject(sta_section, "label", "Wifi Sta");
  cJSON_AddStringToObject(sta_section, "name", "expand_wifista");
  cJSON_AddNumberToObject(sta_section, "value", expand_wifista);

  esp_wifi_get_config(WIFI_IF_STA, &wifi_cfg);
  cJSON *sta_elements = cJSON_CreateArray();
  add_text_element(sta_elements, "Sta MAC", "sta_mac", sta_mac);
  add_text_element(sta_elements, "Sta Address", "sta_address", sta_ip);
  add_text_element(sta_elements, "Sta SSID", "sta_ssid", (char *)wifi_cfg.sta.ssid);

  cJSON_AddItemToObject(sta_section, "elements", sta_elements);
  cJSON_AddItemToArray(root, sta_section);

  cJSON *cmd_section = cJSON_CreateObject();
  cJSON_AddStringToObject(cmd_section, "label", "Command");
  cJSON_AddStringToObject(cmd_section, "name", "expand_command");
  cJSON_AddNumberToObject(cmd_section, "value", expand_command);

  cJSON *cmd_elements = cJSON_CreateArray();

  cJSON *btn = cJSON_CreateObject();
  cJSON_AddStringToObject(btn, "type", "button");
  cJSON_AddStringToObject(btn, "label", "REBOOT");
  cJSON_AddStringToObject(btn, "name", "reboot");
  cJSON_AddStringToObject(btn, "value", "reboot");
  cJSON_AddStringToObject(btn, "confirm", "Are you sure you want to reboot?");
  cJSON_AddItemToArray(cmd_elements, btn);

  cJSON_AddItemToObject(cmd_section, "elements", cmd_elements);
  cJSON_AddItemToArray(root, cmd_section);

  char *json_out = cJSON_PrintUnformatted(root);

  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  httpd_resp_set_type(req, "application/json");
  httpd_resp_send(req, json_out, HTTPD_RESP_USE_STRLEN);

  cJSON_Delete(root);
  free(json_out);

  return ESP_OK;
}

esp_err_t config_handler(httpd_req_t *req)
{
  int total = req->content_len;
  char *buf = malloc(total + 1);
  if (!buf)
    return ESP_ERR_NO_MEM;

  int received = httpd_req_recv(req, buf, total);
  if (received <= 0)
  {
    free(buf);
    return ESP_FAIL;
  }
  buf[received] = 0;

  if (strcmp(buf, "{}") != 0)
  {
    cJSON *doc = cJSON_Parse(buf);
    if (doc)
    {

      json_copy_str(doc, "ap_ssid", devcfg.ap_ssid, sizeof(devcfg.ap_ssid));
      json_copy_str(doc, "ap_key", devcfg.ap_key, sizeof(devcfg.ap_key));

      devcfg.sta_enable = json_get_enabled(doc, "sta_enable", devcfg.sta_enable);
      json_copy_str(doc, "sta_ssid", devcfg.sta_ssid, sizeof(devcfg.sta_ssid));
      json_copy_str(doc, "sta_key", devcfg.sta_key, sizeof(devcfg.sta_key));

      devcfg.beep_enable = json_get_enabled(doc, "beep_enable", devcfg.beep_enable);
      devcfg.analog_enable = json_get_enabled(doc, "analog_enable", devcfg.analog_enable);
      devcfg.display_enable = json_get_enabled(doc, "display_enable", devcfg.display_enable);
      devcfg.ads1115_enable = json_get_enabled(doc, "ads1115_enable", devcfg.ads1115_enable);
      devcfg.post_enable = json_get_enabled(doc, "post_enable", devcfg.post_enable);
      json_copy_str(doc, "api_url", devcfg.api_url, sizeof(devcfg.api_url));
      json_copy_str(doc, "api_key", devcfg.api_key, sizeof(devcfg.api_key));

      // if ((v = cJSON_GetObjectItem(doc, "alarm_duration_limit")))
      //   alarm_duration_limit = v->valueint;

      config_save(&devcfg);

      wifi_config_t sta_config = {0};
      strncpy((char *)sta_config.sta.ssid,
              devcfg.sta_ssid,
              sizeof(sta_config.sta.ssid));
      strncpy((char *)sta_config.sta.password,
              devcfg.sta_key,
              sizeof(sta_config.sta.password));
      esp_err_t wifi_err = esp_wifi_set_config(WIFI_IF_STA, &sta_config);
      if (wifi_err == ESP_OK)
      {
        if (devcfg.sta_enable)
          wifi_sta_enable();
        else
          wifi_sta_disable();
      }
      cJSON_Delete(doc);
    }
  }
  free(buf);

  cJSON *root = cJSON_CreateArray();
  cJSON *obj;

  cJSON *ap_section = cJSON_CreateObject();
  cJSON_AddStringToObject(ap_section, "label", "Wifi AP");
  cJSON_AddStringToObject(ap_section, "name", "expand_wifiap");
  cJSON_AddNumberToObject(ap_section, "value", 1);

  cJSON *ap_elements = cJSON_CreateArray();

  obj = cJSON_CreateObject();
  cJSON_AddStringToObject(obj, "type", "text");
  cJSON_AddStringToObject(obj, "label", "AP SSID");
  cJSON_AddStringToObject(obj, "name", "ap_ssid");
  cJSON_AddStringToObject(obj, "value", devcfg.ap_ssid);
  cJSON_AddItemToArray(ap_elements, obj);

  obj = cJSON_CreateObject();
  cJSON_AddStringToObject(obj, "type", "text");
  cJSON_AddStringToObject(obj, "label", "AP Key");
  cJSON_AddStringToObject(obj, "name", "ap_key");
  cJSON_AddStringToObject(obj, "value", devcfg.ap_key);
  cJSON_AddItemToArray(ap_elements, obj);

  cJSON_AddItemToObject(ap_section, "elements", ap_elements);
  cJSON_AddItemToArray(root, ap_section);

  cJSON *sta_section = cJSON_CreateObject();
  cJSON_AddStringToObject(sta_section, "label", "Wifi Sta");
  cJSON_AddStringToObject(sta_section, "name", "expand_wifista");
  cJSON_AddNumberToObject(sta_section, "value", 1);

  cJSON *sta_elements = cJSON_CreateArray();

  /*
  cJSON *sel = cJSON_CreateObject();
  cJSON_AddStringToObject(sel, "type", "select");
  cJSON_AddStringToObject(sel, "label", "Wifi Sta");
  cJSON_AddStringToObject(sel, "name", "sta_enable");
  cJSON_AddNumberToObject(sel, "value", devcfg.sta_enable);

  cJSON *options = cJSON_CreateArray();
  cJSON *opt = cJSON_CreateArray();
  cJSON_AddItemToArray(opt, cJSON_CreateString("0"));
  cJSON_AddItemToArray(opt, cJSON_CreateString("Disabled"));
  cJSON_AddItemToArray(options, opt);

  opt = cJSON_CreateArray();
  cJSON_AddItemToArray(opt, cJSON_CreateString("1"));
  cJSON_AddItemToArray(opt, cJSON_CreateString("Enabled"));
  cJSON_AddItemToArray(options, opt);

  cJSON_AddItemToObject(sel, "options", options);
  cJSON_AddItemToArray(sta_elements, sel);
  */
  json_add_select(sta_elements, "sta_enable", "Wifi Sta", devcfg.sta_enable);

  /*
  uint16_t ap_count = 0;
  wifi_scan_config_t scan_config = {
      .ssid = 0,
      .bssid = 0,
      .channel = 0,
      .show_hidden = true};

  esp_wifi_scan_start(&scan_config, true);
  esp_wifi_scan_get_ap_num(&ap_count);
  wifi_ap_record_t *ap_records = malloc(sizeof(wifi_ap_record_t) * ap_count);
  esp_wifi_scan_get_ap_records(&ap_count, ap_records);
  */

  cJSON *sel_ssid = cJSON_CreateObject();
  cJSON_AddStringToObject(sel_ssid, "type", "select");
  cJSON_AddStringToObject(sel_ssid, "label", "Sta SSID");
  cJSON_AddStringToObject(sel_ssid, "name", "sta_ssid");
  cJSON_AddStringToObject(sel_ssid, "value", devcfg.sta_ssid);

  cJSON *options = cJSON_CreateArray();
  /*
   for (int i = 0; i < ap_count; i++)
   {
     int rssi = ap_records[i].rssi;

     int quality;
     if (rssi <= -100)
       quality = 0;
     else if (rssi >= -50)
       quality = 100;
     else
       quality = 2 * (rssi + 100);

     char label[96];

     if (ap_records[i].authmode != WIFI_AUTH_OPEN)
       snprintf(label, sizeof(label), "%s %d%% 🔒", ap_records[i].ssid, quality);
     else
       snprintf(label, sizeof(label), "%s %d%%", ap_records[i].ssid, quality);

     cJSON *opt = cJSON_CreateArray();
     cJSON_AddItemToArray(opt, cJSON_CreateString((char *)ap_records[i].ssid));
     cJSON_AddItemToArray(opt, cJSON_CreateString(label));
     cJSON_AddItemToArray(options, opt);
   }
  if (ap_count == 0)
  {
    cJSON *opt = cJSON_CreateArray();
    cJSON_AddItemToArray(opt, cJSON_CreateString(""));
    cJSON_AddItemToArray(opt, cJSON_CreateString(""));
    cJSON_AddItemToArray(options, opt);
  }

  cJSON_AddItemToObject(sel_ssid, "options", options);
   */
  cJSON *opt = cJSON_CreateArray();
  cJSON_AddItemToArray(opt, cJSON_CreateString(""));
  cJSON_AddItemToArray(opt, cJSON_CreateString(""));
  cJSON_AddItemToArray(options, opt);
  cJSON_AddItemToArray(sta_elements, sel_ssid);

  // txt = cJSON_CreateObject();
  // cJSON_AddStringToObject(txt, "type", "text");
  // cJSON_AddStringToObject(txt, "label", "Sta SSID");
  // cJSON_AddStringToObject(txt, "name", "sta_ssid");
  // cJSON_AddStringToObject(txt, "value", devcfg.sta_ssid);
  // cJSON_AddItemToArray(sta_elements, txt);

  obj = cJSON_CreateObject();
  cJSON_AddStringToObject(obj, "type", "text");
  cJSON_AddStringToObject(obj, "label", "Sta Key");
  cJSON_AddStringToObject(obj, "name", "sta_key");
  cJSON_AddStringToObject(obj, "value", devcfg.sta_key);
  cJSON_AddItemToArray(sta_elements, obj);

  cJSON_AddItemToObject(sta_section, "elements", sta_elements);
  cJSON_AddItemToArray(root, sta_section);

  cJSON *comp_section = cJSON_CreateObject();
  cJSON_AddStringToObject(comp_section, "label", "Components");
  cJSON_AddStringToObject(comp_section, "name", "expand_component");
  cJSON_AddNumberToObject(comp_section, "value", 1);

  cJSON *comp_elements = cJSON_CreateArray();

  json_add_select(comp_elements, "beep_enable", "Beep", devcfg.beep_enable);
  json_add_select(comp_elements, "analog_enable", "Analog", devcfg.analog_enable);
  json_add_select(comp_elements, "display_enable", "Display", devcfg.display_enable);
  json_add_select(comp_elements, "ads1115_enable", "ADS1115", devcfg.ads1115_enable);

  cJSON_AddItemToObject(comp_section, "elements", comp_elements);
  cJSON_AddItemToArray(root, comp_section);

  cJSON *api_section = cJSON_CreateObject();
  cJSON_AddStringToObject(api_section, "label", "API Post");
  cJSON_AddStringToObject(api_section, "name", "expand_post");
  cJSON_AddNumberToObject(api_section, "value", 1);

  cJSON *api_elements = cJSON_CreateArray();

  json_add_select(api_elements, "post_enable", "API Post", devcfg.post_enable);

  obj = cJSON_CreateObject();
  cJSON_AddStringToObject(obj, "type", "text");
  cJSON_AddStringToObject(obj, "label", "API url");
  cJSON_AddStringToObject(obj, "name", "api_url");
  cJSON_AddStringToObject(obj, "value", devcfg.api_url);
  cJSON_AddItemToArray(api_elements, obj);

  obj = cJSON_CreateObject();
  cJSON_AddStringToObject(obj, "type", "text");
  cJSON_AddStringToObject(obj, "label", "API key");
  cJSON_AddStringToObject(obj, "name", "api_key");
  cJSON_AddStringToObject(obj, "value", devcfg.api_key);
  cJSON_AddItemToArray(api_elements, obj);

  cJSON_AddItemToObject(api_section, "elements", api_elements);
  cJSON_AddItemToArray(root, api_section);

  // cJSON *alarm = cJSON_CreateObject();
  // cJSON_AddStringToObject(alarm, "label", "Alarm");
  // cJSON_AddStringToObject(alarm, "name", "expand_alarm");
  // cJSON_AddNumberToObject(alarm, "value", 1);

  // cJSON *alarm_elements = cJSON_CreateArray();
  // cJSON_AddItemToObject(alarm, "elements", alarm_elements);

  // txt = cJSON_CreateObject();
  // cJSON_AddStringToObject(txt, "type", "text");
  // cJSON_AddStringToObject(txt, "label", "Alarm Duration");
  // cJSON_AddStringToObject(txt, "name", "alarm_duration_limit");
  // cJSON_AddNumberToObject(txt, "value", alarm_duration_limit);
  // cJSON_AddItemToArray(alarm_elements, txt);

  // cJSON_AddItemToArray(root, alarm);

  cJSON *page_section = cJSON_CreateObject();
  cJSON_AddStringToObject(page_section, "label", "Page");
  cJSON_AddStringToObject(page_section, "name", "expand_page");
  cJSON_AddNumberToObject(page_section, "value", 1);

  cJSON *page_elements = cJSON_CreateArray();

  obj = cJSON_CreateObject();
  cJSON_AddStringToObject(obj, "type", "button");
  cJSON_AddStringToObject(obj, "label", "UPDATE");
  cJSON_AddStringToObject(obj, "name", "update");
  cJSON_AddStringToObject(obj, "value", "update");
  cJSON_AddItemToArray(page_elements, obj);

  cJSON_AddItemToObject(page_section, "elements", page_elements);
  cJSON_AddItemToArray(root, page_section);

  char *json_out = cJSON_PrintUnformatted(root);
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  httpd_resp_set_type(req, "application/json");
  httpd_resp_send(req, json_out, HTTPD_RESP_USE_STRLEN);

  free(json_out);
  cJSON_Delete(root);

  return ESP_OK;
}

esp_err_t app_handler(httpd_req_t *req)
{
  // uint8_t refresh = 2;
  int total = req->content_len;
  char *buf = malloc(total + 1);
  if (!buf)
    return ESP_ERR_NO_MEM;

  int received = httpd_req_recv(req, buf, total);
  if (received <= 0)
  {
    free(buf);
    return ESP_FAIL;
  }
  buf[received] = 0;

  if (strcmp(buf, "{}") != 0)
  {
    cJSON *doc = cJSON_Parse(buf);
    if (doc)
    {
      // cJSON *item;

      // item = cJSON_GetObjectItem(doc, "refresh");
      // if (item)
      //   refresh = item->valueint;

      cJSON_Delete(doc);
    }
  }
  free(buf);

  cJSON *root = cJSON_CreateArray();
  cJSON *obj;

  cJSON *section = cJSON_CreateObject();
  cJSON_AddStringToObject(section, "label", "WS Debug");
  cJSON_AddStringToObject(section, "name", "expand_ws_debug");
  cJSON_AddNumberToObject(section, "value", 1);

  cJSON *elements = cJSON_CreateArray();

  obj = cJSON_CreateObject();
  cJSON_AddStringToObject(obj, "type", "textarea");
  cJSON_AddStringToObject(obj, "label", "Debug");
  cJSON_AddStringToObject(obj, "name", "ws_debug");
  cJSON_AddStringToObject(obj, "value", "");
  cJSON_AddItemToArray(elements, obj);

  obj = cJSON_CreateObject();
  cJSON_AddStringToObject(obj, "type", "text");
  cJSON_AddStringToObject(obj, "label", "Command");
  cJSON_AddStringToObject(obj, "name", "ws_command");
  cJSON_AddStringToObject(obj, "value", "");
  cJSON_AddItemToArray(elements, obj);

  obj = cJSON_CreateObject();
  cJSON_AddStringToObject(obj, "type", "button");
  cJSON_AddStringToObject(obj, "label", "SEND");
  cJSON_AddStringToObject(obj, "name", "ws_send");
  cJSON_AddStringToObject(obj, "value", "send");
  cJSON_AddItemToArray(elements, obj);

  cJSON_AddItemToObject(section, "elements", elements);
  cJSON_AddItemToArray(root, section);

  char *json_out = cJSON_PrintUnformatted(root);
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  httpd_resp_set_type(req, "application/json");
  httpd_resp_send(req, json_out, HTTPD_RESP_USE_STRLEN);

  free(json_out);
  cJSON_Delete(root);

  return ESP_OK;
}

static esp_err_t ota_update_handler(httpd_req_t *req)
{
  if (req->content_len <= 0)
  {
    httpd_resp_send_err(req, HTTPD_411_LENGTH_REQUIRED,
                        "Content-Length required");
    return ESP_ERR_INVALID_SIZE;
  }

  char content_type[64];
  if (httpd_req_get_hdr_value_str(req, "Content-Type", content_type, sizeof(content_type)) != ESP_OK ||
      strncmp(content_type, "application/octet-stream", strlen("application/octet-stream")) != 0)
  {
    ESP_LOGW(TAG, "OTA rejected: invalid content type: %s", content_type);
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
                        "Upload firmware as application/octet-stream");
    return ESP_ERR_INVALID_ARG;
  }

  esp_ota_handle_t ota_handle;
  const esp_partition_t *update_partition = esp_ota_get_next_update_partition(NULL);
  if (!update_partition)
  {
    ESP_LOGE(TAG, "OTA failed: no update partition available");
    httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "No OTA partition available");
    return ESP_ERR_NOT_FOUND;
  }

  ESP_LOGI(TAG, "OTA starting: partition=%s size=%d bytes",
           update_partition->label, req->content_len);
  esp_err_t err = esp_ota_begin(update_partition, OTA_SIZE_UNKNOWN, &ota_handle);
  if (err != ESP_OK)
  {
    ESP_LOGE(TAG, "OTA begin failed: 0x%x", err);
    httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OTA begin failed");
    return err;
  }
  char buf[1024];
  int remaining = req->content_len;
  int received_total = 0;
  int next_progress = 64 * 1024;
  while (remaining > 0)
  {
    int recv_len = httpd_req_recv(req, buf, remaining > sizeof(buf) ? sizeof(buf) : remaining);
    if (recv_len <= 0)
    {
      esp_ota_abort(ota_handle);
      ESP_LOGE(TAG, "OTA receive failed after %d bytes", received_total);
      httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST,
                          "Incomplete OTA upload");
      return ESP_FAIL;
    }
    err = esp_ota_write(ota_handle, buf, recv_len);
    if (err != ESP_OK)
    {
      esp_ota_abort(ota_handle);
      ESP_LOGE(TAG, "OTA write failed after %d bytes: 0x%x", received_total, err);
      httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OTA write failed");
      return err;
    }
    remaining -= recv_len;
    received_total += recv_len;
    if (received_total >= next_progress)
    {
      ESP_LOGI(TAG, "OTA progress: %d/%d bytes", received_total, req->content_len);
      next_progress += 64 * 1024;
    }
  }
  err = esp_ota_end(ota_handle);
  if (err != ESP_OK)
  {
    ESP_LOGE(TAG, "OTA image validation failed after %d bytes: 0x%x", received_total, err);
    httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Invalid firmware image");
    return err;
  }
  err = esp_ota_set_boot_partition(update_partition);
  if (err != ESP_OK)
  {
    ESP_LOGE(TAG, "OTA boot partition update failed: 0x%x", err);
    httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Failed to set boot partition");
    return err;
  }
  ESP_LOGI(TAG, "OTA success: %d bytes written to partition %s; rebooting",
           received_total, update_partition->label);
  httpd_resp_sendstr(req, "Update complete. Rebooting...");
  vTaskDelay(pdMS_TO_TICKS(1000));
  esp_restart();
  return ESP_OK;
}

static esp_err_t firmware_handler(httpd_req_t *req)
{
  /*
  const char *html =
      "<html><body><h2>ESP32 OTA Update</h2>"
      "<form method='POST' action='/update' enctype='application/octet-stream'>"
      "<input type='file' name='firmware'><br><br>"
      "<input type='submit' value='Upload'>"
      "</form></body></html>";
  httpd_resp_sendstr(req, html);
  */
  cJSON *root = cJSON_CreateArray();
  cJSON *obj;

  cJSON *section = cJSON_CreateObject();
  cJSON_AddStringToObject(section, "label", "Firmware Upgrade");
  cJSON_AddStringToObject(section, "name", "firmware_upgrade");
  cJSON_AddStringToObject(section, "value", "1");

  cJSON *elements = cJSON_CreateArray();

  obj = cJSON_CreateObject();
  cJSON_AddStringToObject(obj, "type", "file");
  cJSON_AddStringToObject(obj, "label", "File");
  cJSON_AddStringToObject(obj, "name", "file");
  cJSON_AddStringToObject(obj, "value", "");
  cJSON_AddStringToObject(obj, "accept", ".bin");
  cJSON_AddItemToArray(elements, obj);

  obj = cJSON_CreateObject();
  cJSON_AddStringToObject(obj, "type", "button");
  cJSON_AddStringToObject(obj, "label", "UPLOAD");
  cJSON_AddStringToObject(obj, "name", "upload");
  cJSON_AddStringToObject(obj, "value", "upload");
  cJSON_AddItemToArray(elements, obj);

  cJSON_AddItemToObject(section, "elements", elements);
  cJSON_AddItemToArray(root, section);

  char *json_out = cJSON_PrintUnformatted(root);

  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  httpd_resp_set_type(req, "application/json");
  httpd_resp_send(req, json_out, HTTPD_RESP_USE_STRLEN);

  free(json_out);
  cJSON_Delete(root);

  return ESP_OK;
}

static esp_err_t wifi_scan_handler(httpd_req_t *req)
{
  wifi_scan_config_t scan_config = {
      .ssid = 0,
      .bssid = 0,
      .channel = 0,
      .show_hidden = true};

  ESP_ERROR_CHECK(esp_wifi_scan_start(&scan_config, true));

  uint16_t ap_count = 0;
  esp_wifi_scan_get_ap_num(&ap_count);

  wifi_ap_record_t *ap_records = malloc(sizeof(wifi_ap_record_t) * ap_count);

  if (!ap_records)
    return ESP_ERR_NO_MEM;

  ESP_ERROR_CHECK(esp_wifi_scan_get_ap_records(&ap_count, ap_records));

  cJSON *root = cJSON_CreateArray();

  for (int i = 0; i < ap_count; i++)
  {
    cJSON *obj = cJSON_CreateObject();

    int rssi = ap_records[i].rssi;

    int quality;
    if (rssi <= -100)
      quality = 0;
    else if (rssi >= -50)
      quality = 100;
    else
      quality = 2 * (rssi + 100);

    char bssid[18];
    sprintf(bssid,
            "%02X:%02X:%02X:%02X:%02X:%02X",
            ap_records[i].bssid[0],
            ap_records[i].bssid[1],
            ap_records[i].bssid[2],
            ap_records[i].bssid[3],
            ap_records[i].bssid[4],
            ap_records[i].bssid[5]);

    cJSON_AddNumberToObject(obj, "rssi", rssi);
    cJSON_AddNumberToObject(obj, "signal", quality);
    cJSON_AddStringToObject(obj, "ssid", (char *)ap_records[i].ssid);
    cJSON_AddStringToObject(obj, "bssid", bssid);
    cJSON_AddNumberToObject(obj, "channel", ap_records[i].primary);
    cJSON_AddNumberToObject(obj, "secure", ap_records[i].authmode);
    cJSON_AddBoolToObject(obj, "hidden", strlen((char *)ap_records[i].ssid) == 0);

    cJSON_AddItemToArray(root, obj);
  }

  char *json = cJSON_PrintUnformatted(root);

  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  httpd_resp_set_type(req, "application/json");
  httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);

  free(json);
  cJSON_Delete(root);
  free(ap_records);

  return ESP_OK;
}

static void ws_add_client(httpd_req_t *req)
{
  int fd = httpd_req_to_sockfd(req);
  ws_mgr.server = req->handle;

  if (!ws_mgr.lock)
    ws_mgr.lock = xSemaphoreCreateMutex();
  if (!ws_mgr.lock)
    return;

  xSemaphoreTake(ws_mgr.lock, portMAX_DELAY);

  bool already_added = false;
  for (int i = 0; i < ws_mgr.count; i++)
  {
    if (ws_mgr.clients[i] == fd)
    {
      already_added = true;
      break;
    }
  }

  if (!already_added && ws_mgr.count < MAX_WS_CLIENTS)
  {
    ws_mgr.clients[ws_mgr.count++] = fd;
    ESP_LOGI(TAG, "WS client added fd=%d total=%d",
             fd, ws_mgr.count);
  }

  xSemaphoreGive(ws_mgr.lock);
}

static void ws_remove_client(int fd)
{
  if (!ws_mgr.lock)
    return;
  xSemaphoreTake(ws_mgr.lock, portMAX_DELAY);

  for (int i = 0; i < ws_mgr.count; i++)
  {
    if (ws_mgr.clients[i] == fd)
    {
      for (int j = i; j < ws_mgr.count - 1; j++)
        ws_mgr.clients[j] = ws_mgr.clients[j + 1];

      ws_mgr.count--;
      break;
    }
  }

  xSemaphoreGive(ws_mgr.lock);
}

void ws_broadcast(const char *data, size_t len)
{
  if (!ws_mgr.server)
    return;
  if (!ws_mgr.lock)
    return;

  httpd_ws_frame_t ws_pkt = {
      .payload = (uint8_t *)data,
      .len = len,
      .type = HTTPD_WS_TYPE_TEXT};

  xSemaphoreTake(ws_mgr.lock, portMAX_DELAY);

  for (int i = 0; i < ws_mgr.count;)
  {
    int fd = ws_mgr.clients[i];

    esp_err_t err = httpd_ws_send_frame_async(
        ws_mgr.server,
        fd,
        &ws_pkt);

    if (err != ESP_OK)
    {
      ESP_LOGW(TAG, "Removing dead WS client fd=%d", fd);

      /* remove client */
      for (int j = i; j < ws_mgr.count - 1; j++)
        ws_mgr.clients[j] = ws_mgr.clients[j + 1];

      ws_mgr.count--;
      continue; // don't increment i
    }

    i++;
  }

  xSemaphoreGive(ws_mgr.lock);
}

static esp_err_t ws_handler(httpd_req_t *req)
{
  if (req->method == HTTP_GET)
  {
    ESP_LOGI(TAG, "WebSocket handshake done");
    ws_add_client(req);
    return ESP_OK;
  }

  httpd_ws_frame_t ws_pkt = {0};
  ws_pkt.type = HTTPD_WS_TYPE_TEXT;

  /* Get frame length */
  esp_err_t ret = httpd_ws_recv_frame(req, &ws_pkt, 0);
  if (ret != ESP_OK)
    return ret;

  if (ws_pkt.len)
  {
    ws_pkt.payload = malloc(ws_pkt.len + 1);
    if (!ws_pkt.payload)
      return ESP_ERR_NO_MEM;
    esp_err_t recv_result = httpd_ws_recv_frame(req, &ws_pkt, ws_pkt.len);
    if (recv_result != ESP_OK)
    {
      free(ws_pkt.payload);
      return recv_result;
    }
    ws_pkt.payload[ws_pkt.len] = 0;
  }

  if (ws_pkt.type == HTTPD_WS_TYPE_CLOSE)
  {
    ws_remove_client(httpd_req_to_sockfd(req));
  }

  if (ws_pkt.len)
  {
    ESP_LOGI(TAG, "Received: %s", ws_pkt.payload);
    /* Echo back */
    httpd_ws_send_frame(req, &ws_pkt);
    free(ws_pkt.payload);
  }

  return ESP_OK;
}

void webserver_start(void)
{
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  httpd_handle_t server = NULL;
  ws_mgr.lock = xSemaphoreCreateMutex();
  if (!ws_mgr.lock)
  {
    ESP_LOGE(TAG, "failed to create WebSocket mutex");
    return;
  }
  if (httpd_start(&server, &config) == ESP_OK)
  {
    httpd_uri_t uris[] = {
        {"/", HTTP_GET, index_handler, NULL, false, false, NULL},
        {"/system", HTTP_POST, system_handler, NULL, false, false, NULL},
        {"/config", HTTP_POST, config_handler, NULL, false, false, NULL},
        {"/app", HTTP_POST, app_handler, NULL, false, false, NULL},
        {"/firmware", HTTP_POST, firmware_handler, NULL, false, false, NULL},
        {"/upload", HTTP_POST, ota_update_handler, NULL, false, false, NULL},
        {"/scan", HTTP_GET, wifi_scan_handler, NULL, false, false, NULL},
        {"/ws", HTTP_GET, ws_handler, NULL, true, true, NULL}};
    for (int i = 0; i < 8; i++)
      httpd_register_uri_handler(server, &uris[i]);

  }
  ESP_LOGI(TAG, "webserver started");
}
