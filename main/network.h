#ifndef NETWORK_H
#define NETWORK_H

#include "esp_netif.h"

extern esp_netif_t *ap_netif;
extern esp_netif_t *sta_netif;

void network_start(void);
void wifi_sta_disable(void);
void wifi_sta_enable(void);
#endif
