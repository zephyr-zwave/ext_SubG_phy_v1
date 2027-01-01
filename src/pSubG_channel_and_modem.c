/*
 * Copyright 2018 Oticon A/S
 * Copyright (c) 2026-2027 Yago Fontoura do Rosario <yago.rosario@hotmail.com.br>
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * @file
 * @brief Wrapper of the channel and modem models (derived from ext_2G4_phy_v1).
 */
#include <dlfcn.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "bs_types.h"
#include "bs_tracing.h"
#include "bs_oswrap.h"
#include "bs_rand_main.h"
#include "bs_rand_inline.h"
#include "bs_pc_SubG_utils.h"
#include "channel_if.h"
#include "modem_if.h"
#include "pSubG_channel_and_modem.h"
#include "pSubG_dump.h"
#include "pSubG_tx_list.h"

/** Longest file name of a library. */
#define LIB_NAME_SIZE 1024

/** Number of devices. */
static uint n_devs;

/** The channel library and its functions. */
static struct {
  void *lib;
  __typeof__(&channel_init) init;
  __typeof__(&channel_calc) calc;
  __typeof__(&channel_delete) delete;
} channel;

/** The modem library of a device, its functions, and its status. */
typedef struct {
  void *lib;
  __typeof__(&modem_init) init;
  __typeof__(&modem_delete) delete;
  __typeof__(&modem_analog_rx) analog_rx;
  __typeof__(&modem_digital_perf_sync) perf_sync;
  __typeof__(&modem_digital_perf_ber) perf_ber;
  __typeof__(&modem_digital_RSSI) RSSI;
  void *obj;
  rec_status_t rec;
} modem_t;

/** One element per device. */
static modem_t *modems;

/** @brief Load the library of a @p type ("Channel" or "Modem") called @p name. */
static void *load_lib(const char *type, const char *name) {
  char file_name[LIB_NAME_SIZE];
  void *lib;

  snprintf(file_name, sizeof(file_name), "../lib/lib_SubG%s_%s.so", type, name);
  lib = dlopen(file_name, RTLD_NOW);
  if (lib == NULL) {
    bs_trace_error_line("%s\n", dlerror());
  }
  return lib;
}

/** @brief Get function @p name of library @p lib into the function pointer at @p fptr. */
static void load_func(void *lib, const char *name, void *fptr) {
  /* See the manual page of dlsym() for an explanation of this syntax */
  *(void **)fptr = dlsym(lib, name);
  if (*(void **)fptr == NULL) {
    bs_trace_error_line("%s\n", dlerror());
  }
}

void channel_and_modem_init(pSubG_args_t *args) {
  n_devs = args->n_devs;

  channel.lib = load_lib("Channel", args->channel_name);
  load_func(channel.lib, "channel_init", &channel.init);
  load_func(channel.lib, "channel_calc", &channel.calc);
  load_func(channel.lib, "channel_delete", &channel.delete);
  channel.init(args->channel_argc, args->channel_argv, n_devs);

  modems = bs_calloc(n_devs, sizeof(modem_t));
  for (uint d = 0; d < n_devs; d++) {
    modem_t *m = &modems[d];

    m->rec.att = bs_calloc(n_devs, sizeof(double));
    m->rec.rx_pow = bs_calloc(n_devs, sizeof(double));
    m->lib = load_lib("Modem", args->modem_name[d]);
    load_func(m->lib, "modem_init", &m->init);
    load_func(m->lib, "modem_delete", &m->delete);
    load_func(m->lib, "modem_analog_rx", &m->analog_rx);
    load_func(m->lib, "modem_digital_perf_sync", &m->perf_sync);
    load_func(m->lib, "modem_digital_perf_ber", &m->perf_ber);
    load_func(m->lib, "modem_digital_RSSI", &m->RSSI);
    m->obj = m->init(args->modem_argc[d], args->modem_argv[d], d, n_devs);
  }
}

void channel_and_modem_delete(void) {
  if (modems != NULL) {
    for (uint d = 0; d < n_devs; d++) {
      free(modems[d].rec.att);
      free(modems[d].rec.rx_pow);
      if (modems[d].lib != NULL) {
        if (modems[d].delete != NULL) {
          modems[d].delete(modems[d].obj);
        }
        dlclose(modems[d].lib);
      }
    }
    free(modems);
    modems = NULL;
  }
  if (channel.lib != NULL) {
    if (channel.delete != NULL) {
      channel.delete();
    }
    dlclose(channel.lib);
    channel.lib = NULL;
  }
}

/**
 * @brief Evaluate the channel and the analog part of a receiver.
 *
 * @param tx_nbr Transmitter of interest, or UINT_MAX for none.
 * The other parameters are those of chm_is_packet_synched().
 */
static void calc_analog(uint tx_nbr, uint rx_nbr, pSubG_radioparams_t *radio_params,
                        pSubG_power_t antenna_gain, bs_time_t now) {
  modem_t *m = &modems[rx_nbr];

  channel.calc(tx_l_c.used, tx_l_c.tx_list, tx_nbr, rx_nbr, now, m->rec.att, &m->rec.SNR_ISI);
  for (uint i = 0; i < n_devs; i++) {
    if (tx_l_c.used[i]) {
      m->rec.rx_pow[i] = pSubG_power_to_d(tx_l_c.tx_list[i].tx_s.power_level) - m->rec.att[i]
                         + pSubG_power_to_d(antenna_gain);
    }
  }
  m->analog_rx(m->obj, radio_params, &m->rec.SNR_analog_o, &m->rec.RSSI_meas_power,
               m->rec.rx_pow, &tx_l_c, tx_nbr);
}

/** @brief Total SNR, with all noise sources as uncorrelated Gaussian noise. */
static double combine_SNR(const rec_status_t *rec) {
  double N_ana = pow(10, -rec->SNR_analog_o / 10);
  double N_ISI = pow(10, -rec->SNR_ISI / 10);

  return -10 * log10(N_ana + N_ISI);
}

void chm_update(uint tx_nbr, uint rx_nbr, pSubG_radioparams_t *radio_params,
                pSubG_power_t antenna_gain, bs_time_t now) {
  modem_t *m = &modems[rx_nbr];

  calc_analog(tx_nbr, rx_nbr, radio_params, antenna_gain, now);
  m->rec.SNR_total = combine_SNR(&m->rec);
  m->rec.BER = m->perf_ber(m->obj, radio_params, m->rec.SNR_total);
  m->rec.sync_prob = m->perf_sync(m->obj, radio_params, m->rec.SNR_total,
                                  &tx_l_c.tx_list[tx_nbr].tx_s);
  dump_ModemRx(now, tx_nbr, rx_nbr, n_devs, radio_params, &m->rec);
}

bool chm_is_packet_synched(uint tx_nbr, uint rx_nbr, pSubG_radioparams_t *radio_params,
                           pSubG_power_t antenna_gain, bs_time_t now) {
  chm_update(tx_nbr, rx_nbr, radio_params, antenna_gain, now);
  return bs_random_Bern(modems[rx_nbr].rec.sync_prob);
}

uint chm_bit_errors(uint rx_nbr, uint n_bits) {
  return bs_random_Binomial(n_bits, modems[rx_nbr].rec.BER);
}

pSubG_rssi_power_t chm_RSSImeas(uint rx_nbr, pSubG_radioparams_t *radio_params,
                                pSubG_power_t antenna_gain, bs_time_t now) {
  modem_t *m = &modems[rx_nbr];
  pSubG_rssi_power_t RSSI;

  calc_analog(UINT_MAX, rx_nbr, radio_params, antenna_gain, now);
  m->RSSI(m->obj, radio_params, m->rec.RSSI_meas_power, &RSSI);
  return RSSI;
}
