/*
 * Copyright 2018 Oticon A/S
 * Copyright (c) 2026-2027 Yago Fontoura do Rosario <yago.rosario@hotmail.com.br>
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * @file
 * @brief Status of the ongoing receptions and measurements (derived from ext_2G4_phy_v1).
 */
#ifndef PSUBG_RX_H
#define PSUBG_RX_H

#include <stdbool.h>
#include "bs_types.h"
#include "bs_pc_SubG_types.h"

/** Status of the reception of a device. */
typedef struct {
  /** Request. */
  pSubG_rx_t rx_s;
  /** Channels of the request. */
  pSubG_rx_channel_t channels[PSUBG_RX_MAX_CHANNELS];
  /** Time to hop over all channels once. */
  bs_time_t cycle;
  /** When it stops looking for packets. */
  bs_time_t scan_end;
  /** Since when it has been listening; before it may have been busy with another packet. */
  bs_time_t search_from;
  /** Per transmitter: packets which started before this were already tried and failed. */
  bs_time_t *not_before;

  /** The device is looking for a packet. */
  bool searching;
  /** The device is receiving a packet. */
  bool receiving;
  /** Transmitter of the packet, or -1. */
  int tx_nbr;
  /** The transmission ended before the packet did. */
  bool tx_lost;
  /** The sync word was received. */
  bool synced;
  /** Data rate of the packet. */
  uint32_t bit_rate;
  /** From when bits count. */
  bs_time_t bits_start;
  /** Bit errors are accounted for until here. */
  bs_time_t bits_done;
  /** End of the sync word. */
  bs_time_t sync_end;
  /** End of the packet. */
  bs_time_t packet_end;
  /** Bit errors so far, in the sync word or in the content. */
  uint biterrors;

  /** Response. */
  pSubG_rx_done_t done;
} rx_status_t;

/** Status of the clear channel assessment of a device. */
typedef struct {
  /** Request. */
  pSubG_cca_t req;
  /** Response. */
  pSubG_cca_done_t resp;
  /** When it stops measuring. */
  bs_time_t scan_end;
  /** Next measurement. */
  bs_time_t next_meas;
  /** Measurements so far. */
  uint n_meas;
  /** Sum of all of them, in mW. */
  double RSSI_acc;
} cca_status_t;

#endif
