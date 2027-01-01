/*
 * Copyright 2018 Oticon A/S
 * Copyright (c) 2026-2027 Yago Fontoura do Rosario <yago.rosario@hotmail.com.br>
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * @file
 * @brief Dump of all phy activity to files, or comparison to those of a former run (derived from
 *        ext_2G4_phy_v1).
 */
#ifndef PSUBG_DUMP_H
#define PSUBG_DUMP_H

#include <stdbool.h>
#include "bs_types.h"
#include "pSubG_channel_and_modem.h"
#include "pSubG_rx.h"
#include "pSubG_tx_list.h"

/**
 * @brief Open the files.
 *
 * @param compare Compare to the files there are, instead of writing them.
 * @param stop_on_diff End the simulation in the first difference.
 * @param dump_imm Write each line to disk immediately.
 * @param s Simulation id.
 * @param p Phy id.
 * @param n_devs Number of devices.
 */
void open_dump_files(bool compare, bool stop_on_diff, bool dump_imm, const char *s, const char *p,
                     uint n_devs);

/** @brief Close the files. @return 1 if there were differences, 0 otherwise. */
int close_dump_files(void);

/** @brief Dump a transmission of device @p d which ended. */
void dump_tx(const tx_el_t *tx, uint d, bs_time_t end_time);

/** @brief Dump a reception of device @p d which ended. */
void dump_rx(const rx_status_t *rx, const uint8_t *packet, uint d);

/** @brief Dump a clear channel assessment of device @p d which ended. */
void dump_cca(const cca_status_t *cca, uint d);

/** @brief Dump the conditions in which device @p d receives from device @p tx_nbr. */
void dump_ModemRx(bs_time_t now, uint tx_nbr, uint d, uint n_devs,
                  const pSubG_radioparams_t *radio_params, const rec_status_t *rec);

#endif
