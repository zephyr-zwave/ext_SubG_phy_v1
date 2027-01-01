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
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bs_oswrap.h"
#include "bs_results.h"
#include "bs_tracing.h"
#include "bs_pc_SubG_utils.h"
#include "pSubG_dump.h"

/** Differences after which a file is not compared anymore. */
#define MAX_ERRORS 50
/** Longest line, other than its packet. */
#define LINE_SIZE 4096
/** Longest file name, other than its path. */
#define FILE_NAME_SIZE 64
/** Characters per dumped byte. */
#define BYTE_CHARS 3

/** What is dumped: one file per device of each. */
typedef enum { DUMP_TX, DUMP_RX, DUMP_CCA, DUMP_MODEMRX, N_DUMPS } dump_t;

/** Name and heading of the files. */
static const struct {
  const char *name;
  const char *heading;
} types[N_DUMPS] = {
  [DUMP_TX] = {"Tx",
    "start_time,end_time,packet_duration,packet_period,center_freq,phy_address,modulation,"
    "bit_rate,power_level,preamble_duration,sync_duration,abort_time,recheck_time,"
    "packet_size,packet"},
  [DUMP_RX] = {"Rx",
    "start_time,scan_duration,n_channels,antenna_gain,sync_threshold,abort_time,recheck_time,"
    "tx_nbr,channel,center_freq,modulation,biterrors,rx_time_stamp,end_time,status,RSSI,"
    "packet_size,packet"},
  [DUMP_CCA] = {"CCA",
    "start_time,scan_duration,scan_period,modulation,center_freq,antenna_gain,rssi_threshold,"
    "stop_when_found,abort_time,recheck_time,end_time,RSSI_ave,RSSI_max,rssi_overthreshold"},
  [DUMP_MODEMRX] = {"ModemRx",
    "time,tx_nbr,center_freq,modulation,BER,syncprob,SNR,anaSNR,ISISNR,att[i],rxpow[i]"},
};

/** A file. */
typedef struct {
  /** The file itself, or NULL if it cannot or should not be used. */
  FILE *f;
  /** Lines produced. */
  uint n_lines;
  /** Those which differed. */
  uint n_errors;
} dump_file_t;

/** All files: N_DUMPS per device. */
static dump_file_t (*files)[N_DUMPS];
/** Number of devices. */
static uint n_dev;
/** Compare instead of dumping. */
static bool comp;
/** End the simulation in the first difference. */
static bool stop;

/**
 * @brief Skip the rest of a line.
 *
 * Like bs_skipline(), which misses the end of the file where char is unsigned.
 */
static void skip_line(FILE *f) {
  int c;

  do {
    c = getc(f);
  } while ((c != EOF) && (c != '\n'));
}

void open_dump_files(bool compare, bool stop_on_diff, bool dump_imm, const char *s, const char *p,
                     uint n_devs) {
  char *path = bs_create_result_folder(s);
  size_t name_size = strlen(path) + strlen(p) + FILE_NAME_SIZE;
  char name[name_size];

  comp = compare;
  stop = stop_on_diff;
  n_dev = n_devs;
  files = bs_calloc(n_devs, sizeof(*files));

  for (uint d = 0; d < n_devs; d++) {
    for (int t = 0; t < N_DUMPS; t++) {
      FILE *f;

      snprintf(name, name_size, "%s/d_%s_%02u.%s.csv", path, p, d, types[t].name);
      f = bs_fopen(name, comp ? "r" : "w");
      files[d][t].f = f;
      if (comp) {
        skip_line(f); /* Heading */
      } else {
        if (dump_imm) {
          setvbuf(f, NULL, _IOLBF, 0);
        }
        fprintf(f, "%s\n", types[t].heading);
      }
    }
  }
  free(path);
}

int close_dump_files(void) {
  int differences = 0;

  if (files == NULL) {
    return 0;
  }
  for (uint d = 0; d < n_dev; d++) {
    for (int t = 0; t < N_DUMPS; t++) {
      dump_file_t *file = &files[d][t];

      if (comp && (file->n_lines > 0)) {
        bs_trace_raw(file->n_errors ? 1 : 4, "Check: Device %2u, %s: found %u/%u differences\n",
                     d, types[t].name, file->n_errors, file->n_lines);
      }
      if (file->n_errors) {
        differences = 1;
      }
      if (file->f != NULL) {
        fclose(file->f);
      }
    }
  }
  free(files);
  files = NULL;
  return differences;
}

/** @brief Compare a line which was just produced to the next one in the file. */
static void compare_line(dump_file_t *file, const char *produced, uint d, dump_t t) {
  /* Room for its end, and one more to notice when the line in the file is longer */
  size_t size = strlen(produced) + 3;
  char expected[size];
  int i = 0;

  /* Not bs_readline(), for the same reason as skip_line() */
  if (fgets(expected, size, file->f) == NULL) {
    expected[0] = 0;
  } else if (strchr(expected, '\n') == NULL) {
    skip_line(file->f);
  }
  expected[strcspn(expected, "\n")] = 0;
  if (strcmp(produced, expected) == 0) {
    return;
  }
  file->n_errors++;
  while (produced[i] == expected[i]) {
    i++;
  }
  bs_trace_raw(1, "Comp: Device %u, %s %u differs\n", d, types[t].name, file->n_lines);
  bs_trace_raw(2, "Comp: Read:\"%s\"\n", expected);
  bs_trace_raw(2, "Comp:      \"%s\"\n", produced);
  bs_trace_raw(2, "Comp:       %*s^\n", i, "");
  if (stop) {
    bs_trace_error("Simulation terminated due to differences in kill mode\n");
  }
  if (feof(file->f) || (file->n_errors > MAX_ERRORS)) {
    bs_trace_warning_line("%s of device %u won't be checked anymore\n", types[t].name, d);
    fclose(file->f);
    file->f = NULL;
  }
}

/**
 * @brief Dump or compare a line.
 *
 * @param d Device.
 * @param t Which of its files.
 * @param packet Bytes to put at the end of the line.
 * @param packet_size How many.
 * @param fmt Rest of the line, and its arguments.
 */
static void dump_line(uint d, dump_t t, const uint8_t *packet, size_t packet_size,
                      const char *fmt, ...) {
  dump_file_t *file = &files[d][t];
  char line[LINE_SIZE + packet_size * BYTE_CHARS];
  va_list args;
  size_t n;

  if (file->f == NULL) {
    return;
  }
  va_start(args, fmt);
  n = vsnprintf(line, LINE_SIZE, fmt, args);
  va_end(args);
  n = (n < LINE_SIZE) ? n : LINE_SIZE - 1;
  for (size_t i = 0; i < packet_size; i++) {
    n += sprintf(&line[n], (i == 0) ? "%02X" : " %02X", packet[i]);
  }

  file->n_lines++;
  if (comp) {
    compare_line(file, line, d, t);
  } else {
    fprintf(file->f, "%s\n", line);
  }
}

void dump_tx(const tx_el_t *tx, uint d, bs_time_t end_time) {
  const pSubG_tx_t *s = &tx->tx_s;

  if (files == NULL) {
    return;
  }
  dump_line(d, DUMP_TX, tx->packet, s->packet_size,
            "%"PRItime",%"PRItime",%u,%u,%u,0x%08"PRIX64",%u,%u,%.6f,%u,%u,%"PRItime",%"PRItime
            ",%u,",
            s->start_time, end_time, s->packet_duration, s->packet_period,
            s->radio_params.center_freq, s->phy_address, s->radio_params.modulation, s->bit_rate,
            pSubG_power_to_d(s->power_level), s->preamble_duration, s->sync_duration,
            s->abort.abort_time, s->abort.recheck_time, s->packet_size);
}

void dump_rx(const rx_status_t *rx, const uint8_t *packet, uint d) {
  const pSubG_rx_t *s = &rx->rx_s;
  const pSubG_rx_done_t *done = &rx->done;
  const pSubG_radioparams_t *params = &rx->channels[done->channel].radio_params;

  if (files == NULL) {
    return;
  }
  dump_line(d, DUMP_RX, packet, done->packet_size,
            "%"PRItime",%u,%u,%.6f,%u,%"PRItime",%"PRItime",%i,%u,%u,%u,%u,%"PRItime",%"PRItime
            ",%u,%.6f,%u,",
            s->start_time, s->scan_duration, s->n_channels, pSubG_power_to_d(s->antenna_gain),
            s->sync_threshold, s->abort.abort_time, s->abort.recheck_time,
            rx->tx_nbr, done->channel, params->center_freq, params->modulation,
            rx->biterrors, done->rx_time_stamp, done->end_time, done->status,
            pSubG_RSSI_value_to_dBm(done->rssi), done->packet_size);
}

void dump_cca(const cca_status_t *cca, uint d) {
  const pSubG_cca_t *s = &cca->req;
  const pSubG_cca_done_t *done = &cca->resp;

  if (files == NULL) {
    return;
  }
  dump_line(d, DUMP_CCA, NULL, 0,
            "%"PRItime",%u,%u,%u,%u,%.6f,%.6f,%u,%"PRItime",%"PRItime",%"PRItime",%.6f,%.6f,%u",
            s->start_time, s->scan_duration, s->scan_period, s->radio_params.modulation,
            s->radio_params.center_freq, pSubG_power_to_d(s->antenna_gain),
            pSubG_RSSI_value_to_dBm(s->rssi_threshold), s->stop_when_found,
            s->abort.abort_time, s->abort.recheck_time, done->end_time,
            pSubG_RSSI_value_to_dBm(done->RSSI_ave), pSubG_RSSI_value_to_dBm(done->RSSI_max),
            done->rssi_overthreshold);
}

/** @brief Append to @p s one value for each of the @p n_devs devices which are transmitting. */
static size_t append_values(char *s, size_t n, size_t size, const double *values, uint n_devs) {
  for (uint i = 0; (i < n_devs) && (n < size); i++) {
    n += tx_l_c.used[i] ? snprintf(&s[n], size - n, ",%.6f", values[i])
                        : snprintf(&s[n], size - n, ",NaN");
  }
  return n;
}

void dump_ModemRx(bs_time_t now, uint tx_nbr, uint d, uint n_devs,
                  const pSubG_radioparams_t *radio_params, const rec_status_t *rec) {
  char values[LINE_SIZE / 2] = "";
  size_t n;

  if (files == NULL) {
    return;
  }
  n = append_values(values, 0, sizeof(values), rec->att, n_devs);
  append_values(values, n, sizeof(values), rec->rx_pow, n_devs);
  dump_line(d, DUMP_MODEMRX, NULL, 0, "%"PRItime",%u,%u,%u,%.9f,%.6f,%.6f,%.6f,%.6f%s",
            now, tx_nbr, radio_params->center_freq, radio_params->modulation,
            rec->BER / (double)RAND_MAX, rec->sync_prob / (double)RAND_MAX, rec->SNR_total,
            rec->SNR_analog_o, rec->SNR_ISI, values);
}
