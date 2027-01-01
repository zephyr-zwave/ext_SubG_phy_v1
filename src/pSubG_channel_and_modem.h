/*
 * Copyright 2018 Oticon A/S
 * Copyright (c) 2026-2027 Yago Fontoura do Rosario <yago.rosario@hotmail.com.br>
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * @file
 * @brief Wrapper of the channel and modem models (derived from ext_2G4_phy_v1).
 *
 * One channel model is loaded for all links, and one modem model per device. See channel_if.h
 * and modem_if.h for what they must provide.
 */
#ifndef PSUBG_CHANNEL_AND_MODEM_H
#define PSUBG_CHANNEL_AND_MODEM_H

#include <stdbool.h>
#include "bs_types.h"
#include "bs_pc_SubG_types.h"
#include "pSubG_args.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Reception conditions of a device. */
typedef struct {
  /** Attenuation from each transmitter, in dB. */
  double *att;
  /** Power received from each transmitter, in dBm. */
  double *rx_pow;
  /** SNR limit due to the channel's multipath, in dB. */
  double SNR_ISI;
  /** SNR at the output of the analog part, in dB. */
  double SNR_analog_o;
  /** Total SNR, in dB. */
  double SNR_total;
  /** Power the analog part measures, in dBm. */
  double RSSI_meas_power;
  /** Bit error probability, 0..RAND_PROB_1. */
  uint32_t BER;
  /** Synchronization probability, 0..RAND_PROB_1. */
  uint32_t sync_prob;
} rec_status_t;

/**
 * @brief Load the channel and the modems.
 *
 * @param args Which, and their arguments.
 */
void channel_and_modem_init(pSubG_args_t *args);

/** @brief Unload the channel and the modems. */
void channel_and_modem_delete(void);

/**
 * @brief Evaluate the channel, and draw whether a receiver synchronizes to a transmission.
 *
 * This does not include bit errors in the sync word.
 *
 * @param tx_nbr Device which transmits.
 * @param rx_nbr Device which receives.
 * @param radio_params What the receiver is tuned to.
 * @param antenna_gain Receiver antenna gain.
 * @param now Current time.
 */
bool chm_is_packet_synched(uint tx_nbr, uint rx_nbr, pSubG_radioparams_t *radio_params,
                           pSubG_power_t antenna_gain, bs_time_t now);

/**
 * @brief Evaluate the channel again after some transmission started or ended.
 *
 * The parameters are those of chm_is_packet_synched().
 */
void chm_update(uint tx_nbr, uint rx_nbr, pSubG_radioparams_t *radio_params,
                pSubG_power_t antenna_gain, bs_time_t now);

/**
 * @brief Draw the number of bit errors, in the conditions last evaluated for a receiver.
 *
 * @param rx_nbr The receiver.
 * @param n_bits Bits received in those conditions.
 */
uint chm_bit_errors(uint rx_nbr, uint n_bits);

/**
 * @brief Measure the power in a channel.
 *
 * @param rx_nbr Device which measures.
 * @param radio_params What it is tuned to.
 * @param antenna_gain Receiver antenna gain.
 * @param now Current time.
 * @return The measured power.
 */
pSubG_rssi_power_t chm_RSSImeas(uint rx_nbr, pSubG_radioparams_t *radio_params,
                                pSubG_power_t antenna_gain, bs_time_t now);

#ifdef __cplusplus
}
#endif

#endif
