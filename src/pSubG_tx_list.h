/*
 * Copyright 2018 Oticon A/S
 * Copyright (c) 2026-2027 Yago Fontoura do Rosario <yago.rosario@hotmail.com.br>
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * @file
 * @brief List of transmissions (derived from ext_2G4_phy_v1). The channel and modem models get it.
 */
#ifndef PSUBG_TX_LIST_H
#define PSUBG_TX_LIST_H

#include "bs_types.h"
#include "bs_pc_SubG_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Current or next transmission of a device. */
typedef struct {
  /** Its parameters. */
  pSubG_tx_t tx_s;
  /** Content of its packet, or NULL if it has none. */
  uint8_t *packet;
} tx_el_t;

/** Transmission list container. */
typedef struct {
  /** Changes every time a transmission starts or ends. */
  uint64_t ctr;
  /** One element per device. */
  tx_el_t *tx_list;
  /** One element per device: not 0 while it transmits. */
  uint *used;
} tx_l_c_t;

/** All transmissions. */
extern tx_l_c_t tx_l_c;

/** @brief Allocate the list for @p n_devs devices. */
void txl_create(uint n_devs);

/** @brief Free the list. */
void txl_free(void);

/**
 * @brief Register the next transmission of a device; it is not on air until txl_start_tx().
 *
 * @param d The device.
 * @param tx_s The transmission.
 * @param packet Its content, which the list frees.
 */
void txl_register(uint d, const pSubG_tx_t *tx_s, uint8_t *packet);

/** @brief The registered transmission of device @p d starts. */
void txl_start_tx(uint d);

/** @brief The transmission of device @p d ends. */
void txl_clear(uint d);

#ifdef __cplusplus
}
#endif

#endif
