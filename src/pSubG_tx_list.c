/*
 * Copyright 2018 Oticon A/S
 * Copyright (c) 2026-2027 Yago Fontoura do Rosario <yago.rosario@hotmail.com.br>
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * @file
 * @brief List of transmissions (derived from ext_2G4_phy_v1).
 */
#include <stdlib.h>
#include "bs_oswrap.h"
#include "pSubG_tx_list.h"

tx_l_c_t tx_l_c;

/** Number of devices. */
static uint n_devs;

void txl_create(uint n) {
  n_devs = n;
  tx_l_c.tx_list = bs_calloc(n, sizeof(tx_el_t));
  tx_l_c.used = bs_calloc(n, sizeof(uint));
}

void txl_free(void) {
  if (tx_l_c.tx_list == NULL) {
    return;
  }
  for (uint d = 0; d < n_devs; d++) {
    free(tx_l_c.tx_list[d].packet);
  }
  free(tx_l_c.tx_list);
  free(tx_l_c.used);
  tx_l_c.tx_list = NULL;
  tx_l_c.used = NULL;
}

void txl_register(uint d, const pSubG_tx_t *tx_s, uint8_t *packet) {
  free(tx_l_c.tx_list[d].packet);
  tx_l_c.tx_list[d].tx_s = *tx_s;
  tx_l_c.tx_list[d].packet = packet;
}

void txl_start_tx(uint d) {
  tx_l_c.used[d] = 1;
  tx_l_c.ctr++;
}

void txl_clear(uint d) {
  if (tx_l_c.used[d]) {
    tx_l_c.used[d] = 0;
    tx_l_c.ctr++;
  }
}
