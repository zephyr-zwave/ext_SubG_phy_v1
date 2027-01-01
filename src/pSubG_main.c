/*
 * Copyright 2018 Oticon A/S
 * Copyright (c) 2026-2027 Yago Fontoura do Rosario <yago.rosario@hotmail.com.br>
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * @file
 * @brief Sub-GHz phy: event loop and state of all devices (derived from ext_2G4_phy_v1).
 *
 * See docs/README.md.
 */
#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "bs_oswrap.h"
#include "bs_rand_main.h"
#include "bs_tracing.h"
#include "bs_types.h"
#include "bs_utils.h"
#include "bs_pc_SubG.h"
#include "bs_pc_SubG_utils.h"
#include "pSubG_args.h"
#include "pSubG_channel_and_modem.h"
#include "pSubG_dump.h"
#include "pSubG_func_queue.h"
#include "pSubG_rx.h"
#include "pSubG_tx_list.h"

/** Microseconds in a second. */
#define US_PER_S 1000000

/** Current phy time. */
static bs_time_t current_time;
/** Devices still connected. */
static int nbr_active_devs;
/** Receptions, one per device. */
static rx_status_t *rx_a;
/** Clear channel assessments, one per device. */
static cca_status_t *cca_a;
/** Command line arguments. */
static pSubG_args_t args;

static void handle_next_request(uint d);

/** @brief Device @p d disconnected (or terminated the simulation, depending on @p header). */
static void device_left(uint d, pc_header_t header) {
  fq_remove(d);
  nbr_active_devs -= 1;
  if (header == PB_MSG_TERMINATE) {
    bs_trace_raw_time(4, "Device %u terminated the simulation (there was %i left)\n", d,
                      nbr_active_devs);
    nbr_active_devs = 0;
  } else {
    bs_trace_raw_time(3, "Device %u disconnected (%i left)\n", d, nbr_active_devs);
  }
}

/** @brief The wait of device @p d ends. */
static void f_wait_done(uint d) {
  bs_trace_raw_time(8, "Device %u - Wait done\n", d);
  pSubG_phy_resp_wait(d);
  handle_next_request(d);
}

/**
 * @brief Ask a device for new abort times.
 *
 * @param d The device.
 * @param ab Where they go.
 * @param type Its transaction, for messages.
 * @return False if the device left instead.
 */
static bool pick_abort(uint d, pSubG_abort_t *ab, const char *type) {
  int ret;

  bs_trace_raw_time(8, "Device %u - Reevaluating %s abort\n", d, type);
  ret = pSubG_phy_get_new_abort(d, ab);
  if (ret != 0) {
    device_left(d, ret);
    return false;
  }
  if ((current_time > ab->abort_time) || (current_time > ab->recheck_time)) {
    bs_trace_error_time_line("Device %u requested a %s abort,recheck in %"PRItime",%"PRItime
                             " which has passed\n", d, type, ab->abort_time, ab->recheck_time);
  }
  bs_trace_raw_time(8, "Device %u (%s) requested to reschedule abort,recheck at %"PRItime
                    ",%"PRItime"\n", d, type, ab->abort_time, ab->recheck_time);
  return true;
}

/* ---- Reception ---- */

/** A moment in which a receiver finds a packet. */
typedef struct {
  /** When, or TIME_NEVER. */
  bs_time_t time;
  /** Transmitter. */
  uint tx_nbr;
  /** Index of the receiver's channel. */
  uint channel;
  /** Start of the packet. */
  bs_time_t packet_start;
} catch_t;

/**
 * @brief First time a receiver has listened for long enough to a channel in some interval.
 *
 * @param rx The receiver.
 * @param c Index of the channel.
 * @param from Start of the interval.
 */
static bs_time_t first_visit(const rx_status_t *rx, uint c, bs_time_t from) {
  bs_time_t visit = rx->rx_s.start_time;

  if (rx->rx_s.n_channels == 1) {
    return from;
  }
  for (uint i = 0; i < c; i++) {
    visit += rx->channels[i].dwell_time;
  }
  if (from > visit) {
    visit += (from - visit + rx->cycle - 1) / rx->cycle * rx->cycle;
  }
  return visit + rx->channels[c].dwell_time;
}

/**
 * @brief Update when a receiver finds a packet first, with those of one more transmission.
 *
 * @param rx The receiver.
 * @param d Device which transmits.
 * @param best The earliest one so far.
 */
static void find_catch(const rx_status_t *rx, uint d, catch_t *best) {
  const pSubG_tx_t *tx = &tx_l_c.tx_list[d].tx_s;

  if (tx->packet_duration == 0) {
    return;
  }
  for (uint c = 0; c < rx->rx_s.n_channels; c++) {
    const pSubG_rx_channel_t *ch = &rx->channels[c];
    bs_time_t packet_start = tx->start_time;
    bs_time_t from = BS_MAX(rx->not_before[d], rx->search_from);

    if ((ch->radio_params.modulation != tx->radio_params.modulation)
        || (ch->radio_params.center_freq != tx->radio_params.center_freq)
        || (ch->phy_address != tx->phy_address)
        || (ch->min_preamble > tx->preamble_duration)) {
      continue;
    }
    /* Skip the packets whose preamble is over */
    bs_time_t last_sync = packet_start + tx->preamble_duration - ch->min_preamble;

    if ((from > last_sync) && (tx->packet_period > 0)) {
      packet_start += (from - last_sync + tx->packet_period - 1)
                      / tx->packet_period * tx->packet_period;
    }
    for (; packet_start + tx->packet_duration <= tx->end_time;
         packet_start += tx->packet_period) {
      bs_time_t time;

      if (packet_start >= best->time) {
        break;
      }
      time = first_visit(rx, c, BS_MAX(packet_start, rx->search_from));
      if ((packet_start >= rx->not_before[d]) && (time < best->time)
          && (time <= packet_start + tx->preamble_duration - ch->min_preamble)) {
        *best = (catch_t){time, d, c, packet_start};
        break;
      }
      if (tx->packet_period == 0) {
        break;
      }
    }
  }
}

/** @brief Work out when receiver @p rx finds the next packet of all ongoing transmissions. */
static catch_t next_catch(const rx_status_t *rx) {
  catch_t best = {.time = TIME_NEVER};

  for (uint d = 0; d < args.n_devs; d++) {
    if (tx_l_c.used[d]) {
      find_catch(rx, d, &best);
    }
  }
  return best;
}

/** @brief Schedule the next event of the searching receiver of device @p d. */
static void rx_schedule_search(uint d) {
  const rx_status_t *rx = &rx_a[d];
  bs_time_t next = BS_MIN(rx->scan_end, next_catch(rx).time);

  next = BS_MIN(next, rx->rx_s.abort.abort_time);
  fq_add(BS_MIN(next, rx->rx_s.abort.recheck_time), Rx_Search, d);
}

/** @brief Schedule the next event of the receiver of device @p d, which found a packet. */
static void rx_schedule_receive(uint d) {
  const rx_status_t *rx = &rx_a[d];
  bs_time_t next = rx->synced ? rx->packet_end : rx->sync_end;

  next = BS_MIN(next, rx->rx_s.abort.abort_time);
  fq_add(BS_MIN(next, rx->rx_s.abort.recheck_time), Rx_Receive, d);
}

/** @brief End the reception of device @p d. */
static void rx_done(uint d, pSubG_rx_status_t status) {
  rx_status_t *rx = &rx_a[d];
  const uint8_t *packet = NULL;

  rx->searching = false;
  rx->receiving = false;
  rx->done.status = status;
  rx->done.end_time = current_time;
  rx->done.packet_size = 0;
  if ((status == PSUBG_RXSTATUS_OK)
      || ((status == PSUBG_RXSTATUS_PACKET_ERROR) && args.crcerr_data && !rx->tx_lost)) {
    packet = tx_l_c.tx_list[rx->tx_nbr].packet;
    rx->done.packet_size = tx_l_c.tx_list[rx->tx_nbr].tx_s.packet_size;
  }
  bs_trace_raw_time(8, "Device %u - Rx done (status %u)\n", d, status);
  dump_rx(rx, packet, d);
  pSubG_phy_resp_rx(d, &rx->done, packet);
  handle_next_request(d);
}

/** @brief The receiver of device @p d, in search, may have found a packet or have to stop. */
static void f_rx_search(uint d) {
  rx_status_t *rx = &rx_a[d];
  catch_t found = next_catch(rx);

  if (current_time >= rx->scan_end) {
    rx_done(d, PSUBG_RXSTATUS_NOSYNC);
    return;
  }
  if (current_time >= rx->rx_s.abort.recheck_time) {
    if (!pick_abort(d, &rx->rx_s.abort, "Rx")) {
      rx->searching = false;
      return;
    }
  }
  if (current_time >= rx->rx_s.abort.abort_time) {
    rx_done(d, PSUBG_RXSTATUS_NOSYNC);
    return;
  }
  if (current_time >= found.time) {
    const pSubG_tx_t *tx = &tx_l_c.tx_list[found.tx_nbr].tx_s;
    pSubG_rx_channel_t *ch = &rx->channels[found.channel];

    /* Whatever happens with this packet, do not try it twice */
    rx->not_before[found.tx_nbr] = found.packet_start + 1;
    if (chm_is_packet_synched(found.tx_nbr, d, &ch->radio_params, rx->rx_s.antenna_gain,
                              current_time)) {
      bs_trace_raw_time(8, "Device %u - Rx found a packet of device %u\n", d, found.tx_nbr);
      rx->searching = false;
      rx->receiving = true;
      rx->tx_nbr = found.tx_nbr;
      rx->tx_lost = false;
      rx->synced = false;
      rx->done.channel = found.channel;
      rx->bit_rate = tx->bit_rate;
      rx->sync_end = found.packet_start + tx->preamble_duration + tx->sync_duration;
      rx->packet_end = found.packet_start + tx->packet_duration;
      rx->bits_start = rx->sync_end - tx->sync_duration - ch->min_preamble;
      rx->bits_done = rx->bits_start;
      rx->biterrors = 0;
      rx_schedule_receive(d);
      return;
    }
  }
  rx_schedule_search(d);
}

/** @brief Draw the bit errors which device @p d received since the last time, until now. */
static void rx_count_errors(uint d) {
  rx_status_t *rx = &rx_a[d];
  uint64_t bit_rate = rx->bit_rate;
  uint n_bits;

  if (current_time <= rx->bits_done) {
    return;
  }
  n_bits = (current_time - rx->bits_start) * bit_rate / US_PER_S
           - (rx->bits_done - rx->bits_start) * bit_rate / US_PER_S;
  rx->bits_done = current_time;
  rx->biterrors += rx->tx_lost ? bs_random_Binomial(n_bits, RAND_PROB_1 / 2)
                               : chm_bit_errors(d, n_bits);
}

/** @brief The receiver of device @p d has synchronized, or received the packet, or must stop. */
static void f_rx_receive(uint d) {
  rx_status_t *rx = &rx_a[d];

  rx_count_errors(d);
  if (!rx->synced && (current_time >= rx->sync_end)) {
    if (rx->biterrors > rx->rx_s.sync_threshold) {
      bs_trace_raw_time(8, "Device %u - Rx lost sync (%u errors)\n", d, rx->biterrors);
      rx->receiving = false;
      rx->searching = true;
      rx->tx_nbr = -1;
      rx->search_from = current_time;
      rx->done.channel = 0;
      rx_schedule_search(d);
      return;
    }
    rx->synced = true;
    rx->biterrors = 0;
    rx->done.rx_time_stamp = current_time;
    rx->done.rssi = chm_RSSImeas(d, &rx->channels[rx->done.channel].radio_params,
                                 rx->rx_s.antenna_gain, current_time);
  }
  if (rx->synced && (current_time >= rx->packet_end)) {
    rx_done(d, ((rx->biterrors > 0) || rx->tx_lost) ? PSUBG_RXSTATUS_PACKET_ERROR : PSUBG_RXSTATUS_OK);
    return;
  }
  if (current_time >= rx->rx_s.abort.recheck_time) {
    if (!pick_abort(d, &rx->rx_s.abort, "Rx")) {
      rx->receiving = false;
      return;
    }
  }
  if (current_time >= rx->rx_s.abort.abort_time) {
    rx_done(d, rx->synced ? PSUBG_RXSTATUS_PACKET_ERROR : PSUBG_RXSTATUS_NOSYNC);
    return;
  }
  rx_schedule_receive(d);
}

/** @brief A transmission is about to start or end: account for the bits received until now. */
static void rx_before_tx_change(void) {
  for (uint d = 0; d < args.n_devs; d++) {
    if (rx_a[d].receiving) {
      rx_count_errors(d);
    }
  }
}

/** @brief The transmission of device @p tx_nbr just started or ended: update all receivers. */
static void rx_after_tx_change(uint tx_nbr) {
  for (uint d = 0; d < args.n_devs; d++) {
    rx_status_t *rx = &rx_a[d];

    if (rx->searching) {
      rx_schedule_search(d);
    } else if (rx->receiving && !rx->tx_lost) {
      if (rx->tx_nbr == (int)tx_nbr) {
        rx->tx_lost = true;
      } else {
        chm_update(rx->tx_nbr, d, &rx->channels[rx->done.channel].radio_params,
                   rx->rx_s.antenna_gain, current_time);
      }
    }
  }
}

/* ---- Transmission ---- */

/** @brief Schedule the next event of the ongoing transmission of device @p d. */
static void tx_schedule(uint d) {
  const pSubG_tx_t *tx = &tx_l_c.tx_list[d].tx_s;
  bs_time_t end = BS_MIN(tx->end_time, tx->abort.abort_time);

  if (tx->abort.recheck_time < end) {
    fq_add(tx->abort.recheck_time, Tx_Abort_Reeval, d);
  } else {
    fq_add(end, Tx_End, d);
  }
}

/** @brief The transmission of device @p d starts. */
static void f_tx_start(uint d) {
  bs_trace_raw_time(8, "Device %u - Tx start\n", d);
  rx_before_tx_change();
  txl_start_tx(d);
  tx_schedule(d);
  rx_after_tx_change(d);
}

/** @brief Take the transmission of device @p d off the air. */
static void tx_stop(uint d) {
  dump_tx(&tx_l_c.tx_list[d], d, current_time);
  rx_before_tx_change();
  txl_clear(d);
  rx_after_tx_change(d);
}

/** @brief The transmission of device @p d ends. */
static void f_tx_end(uint d) {
  pSubG_tx_done_t done = {.end_time = current_time};

  bs_trace_raw_time(8, "Device %u - Tx done\n", d);
  tx_stop(d);
  pSubG_phy_resp_tx(d, &done);
  handle_next_request(d);
}

/** @brief Time to ask device @p d about its transmission. */
static void f_tx_abort_reeval(uint d) {
  if (pick_abort(d, &tx_l_c.tx_list[d].tx_s.abort, "Tx")) {
    tx_schedule(d);
  } else {
    tx_stop(d);
  }
}

/* ---- Clear channel assessment ---- */

/** @brief Schedule the next event of the clear channel assessment of device @p d. */
static void cca_schedule(uint d) {
  const cca_status_t *cca = &cca_a[d];
  bs_time_t next = BS_MIN(cca->scan_end, cca->next_meas);

  next = BS_MIN(next, cca->req.abort.abort_time);
  fq_add(BS_MIN(next, cca->req.abort.recheck_time), CCA_Meas, d);
}

/** @brief Device @p d has a power measurement to do, or must stop. */
static void f_cca_meas(uint d) {
  cca_status_t *cca = &cca_a[d];
  pSubG_cca_t *req = &cca->req;

  if ((current_time < cca->scan_end) && (current_time >= req->abort.recheck_time)
      && !pick_abort(d, &req->abort, "CCA")) {
    return;
  }
  if ((current_time < cca->scan_end) && (current_time < req->abort.abort_time)
      && (current_time >= cca->next_meas)) {
    pSubG_rssi_power_t RSSI = chm_RSSImeas(d, &req->radio_params, req->antenna_gain,
                                           current_time);

    cca->RSSI_acc += pow(10, pSubG_RSSI_value_to_dBm(RSSI) / 10);
    cca->resp.RSSI_max = BS_MAX(cca->resp.RSSI_max, RSSI);
    cca->n_meas++;
    cca->next_meas += req->scan_period;
    if (RSSI >= req->rssi_threshold) {
      cca->resp.rssi_overthreshold = 1;
      if (req->stop_when_found) {
        cca->scan_end = current_time;
      }
    }
  }
  if (current_time >= BS_MIN(cca->scan_end, req->abort.abort_time)) {
    bs_trace_raw_time(8, "Device %u - CCA completed\n", d);
    cca->resp.RSSI_ave = (cca->n_meas > 0)
                         ? pSubG_RSSI_value_from_dBm(10 * log10(cca->RSSI_acc / cca->n_meas))
                         : INT32_MIN;
    cca->resp.end_time = current_time;
    dump_cca(cca, d);
    pSubG_phy_resp_cca(d, &cca->resp);
    handle_next_request(d);
    return;
  }
  cca_schedule(d);
}

/* ---- Requests ---- */

/** @brief End the simulation if a transaction of device @p d has impossible times. */
static void check_times(uint d, bs_time_t start, const pSubG_abort_t *abort, const char *type) {
  if (current_time >= start) {
    bs_trace_error_time_line("Device %u wants to start a %s in %"PRItime
                             " which has already passed\n", d, type, start);
  }
  if ((start > abort->abort_time) || (start > abort->recheck_time)) {
    bs_trace_error_time_line("Device %u wants a %s abort or recheck (%"PRItime",%"PRItime
                             ") before its start (%"PRItime")\n",
                             d, type, abort->abort_time, abort->recheck_time, start);
  }
}

/** @brief Device @p d wants to wait. */
static void prepare_wait(uint d) {
  pb_wait_t wait;

  pSubG_phy_get(d, &wait, sizeof(wait));
  bs_trace_raw_time(8, "Device %u wants to wait until %"PRItime"\n", d, wait.end);
  if (current_time > wait.end) {
    bs_trace_error_time_line("Device %u wants to wait until %"PRItime" which has already passed\n",
                             d, wait.end);
  }
  fq_add(wait.end, Wait_Done, d);
}

/** @brief Device @p d wants to transmit. */
static void prepare_tx(uint d) {
  pSubG_tx_t tx;
  uint8_t *packet = NULL;

  pSubG_phy_get(d, &tx, sizeof(tx));
  if (tx.packet_size > PSUBG_MAX_PACKET_SIZE) {
    bs_trace_error_time_line("Device %u wants to transmit %u bytes\n", d, tx.packet_size);
  }
  if (tx.packet_size > 0) {
    packet = bs_malloc(tx.packet_size);
    pSubG_phy_get(d, packet, tx.packet_size);
  }

  check_times(d, tx.start_time, &tx.abort, "Tx");
  if ((tx.start_time >= tx.end_time) || (tx.start_time + tx.packet_duration > tx.end_time)
      || ((uint64_t)tx.preamble_duration + tx.sync_duration > tx.packet_duration)
      || ((tx.packet_duration > 0) && (tx.bit_rate == 0))
      || ((tx.packet_period > 0) && (tx.packet_period < tx.packet_duration))) {
    bs_trace_error_time_line("Device %u wants a Tx with inconsistent durations\n", d);
  }
  bs_trace_raw_time(8, "Device %u wants to Tx in %"PRItime"-%"PRItime" (abort,recheck at %"PRItime
                    ",%"PRItime")\n", d, tx.start_time, tx.end_time, tx.abort.abort_time,
                    tx.abort.recheck_time);
  txl_register(d, &tx, packet);
  fq_add(tx.start_time, Tx_Start, d);
}

/** @brief Device @p d wants to receive. */
static void prepare_rx(uint d) {
  rx_status_t *rx = &rx_a[d];
  pSubG_rx_t *s = &rx->rx_s;

  pSubG_phy_get(d, s, sizeof(*s));
  if ((s->n_channels == 0) || (s->n_channels > PSUBG_RX_MAX_CHANNELS)) {
    bs_trace_error_time_line("Device %u wants to receive in %u channels\n", d, s->n_channels);
  }
  pSubG_phy_get(d, rx->channels, s->n_channels * sizeof(rx->channels[0]));
  check_times(d, s->start_time, &s->abort, "Rx");
  bs_trace_raw_time(8, "Device %u wants to Rx in %u channels from %"PRItime" for %u (abort,recheck "
                    "at %"PRItime",%"PRItime")\n", d, s->n_channels, s->start_time,
                    s->scan_duration, s->abort.abort_time, s->abort.recheck_time);

  rx->cycle = 0;
  for (uint c = 0; c < s->n_channels; c++) {
    rx->cycle += rx->channels[c].dwell_time;
  }
  if ((s->n_channels > 1) && (rx->cycle == 0)) {
    bs_trace_error_time_line("Device %u wants to hop without dwell time\n", d);
  }
  rx->scan_end = (s->scan_duration == PSUBG_RX_SCAN_FOREVER) ? TIME_NEVER
                                                            : s->start_time + s->scan_duration;
  rx->search_from = s->start_time;
  memset(rx->not_before, 0, args.n_devs * sizeof(rx->not_before[0]));
  memset(&rx->done, 0, sizeof(rx->done));
  rx->biterrors = 0;
  rx->tx_nbr = -1;
  rx->receiving = false;
  rx->searching = true;
  rx_schedule_search(d);
}

/** @brief Device @p d wants to do a clear channel assessment. */
static void prepare_cca(uint d) {
  cca_status_t *cca = &cca_a[d];

  memset(cca, 0, sizeof(*cca));
  pSubG_phy_get(d, &cca->req, sizeof(cca->req));
  check_times(d, cca->req.start_time, &cca->req.abort, "CCA");
  if ((cca->req.scan_duration == 0) || (cca->req.scan_period == 0)) {
    bs_trace_error_time_line("Device %u wants a CCA with a duration or period of 0\n", d);
  }
  bs_trace_raw_time(8, "Device %u wants to do a CCA from %"PRItime" for %u\n", d,
                    cca->req.start_time, cca->req.scan_duration);
  cca->scan_end = cca->req.start_time + cca->req.scan_duration;
  cca->next_meas = cca->req.start_time;
  cca->resp.RSSI_max = INT32_MIN;
  cca_schedule(d);
}

/** @brief Wait for the next request of device @p d and act on it. */
static void handle_next_request(uint d) {
  pc_header_t header = pSubG_phy_get_next_request(d);

  switch (header) {
    case PB_MSG_DISCONNECT:
    case PB_MSG_TERMINATE:
      device_left(d, header);
      break;
    case PB_MSG_WAIT:
      prepare_wait(d);
      break;
    case PSUBG_MSG_TX:
      prepare_tx(d);
      break;
    case PSUBG_MSG_RX:
      prepare_rx(d);
      break;
    case PSUBG_MSG_CCA:
      prepare_cca(d);
      break;
    default:
      bs_trace_error_time_line("Device %u violated the protocol (%u)\n", d, header);
      break;
  }
}

/* ---- Main ---- */

/** @brief Free everything. @return Not 0 if there were differences in compare mode. */
static uint8_t main_clean_up(void) {
  int ret;

  bs_trace_raw(9, "main: Cleaning up...\n");
  ret = close_dump_files();
  if (rx_a != NULL) {
    for (uint d = 0; d < args.n_devs; d++) {
      free(rx_a[d].not_before);
    }
    free(rx_a);
    rx_a = NULL;
  }
  free(cca_a);
  cca_a = NULL;
  txl_free();
  channel_and_modem_delete();
  fq_free();
  bs_random_free();
  pSubG_phy_disconnect_all_devices();
  pSubG_clear_args_struct(&args);
  return ret;
}

/** @brief Current phy time, for the traces. */
static bs_time_t get_time(void) {
  return current_time;
}

/** @brief Run the phy. */
int main(int argc, char *argv[]) {
  bs_trace_register_cleanup_function(main_clean_up);
  bs_trace_set_prefix_phy("???");
  bs_trace_register_time_function(get_time);

  pSubG_argsparse(argc, argv, &args);
  bs_random_init(args.rseed);
  channel_and_modem_init(&args);

  bs_trace_raw(7, "main: Connecting...\n");
  pSubG_phy_initcom(args.s_id, args.p_id, args.n_devs);

  fq_init(args.n_devs);
  fq_register_func(Wait_Done, f_wait_done);
  fq_register_func(Tx_Start, f_tx_start);
  fq_register_func(Tx_Abort_Reeval, f_tx_abort_reeval);
  fq_register_func(Tx_End, f_tx_end);
  fq_register_func(Rx_Search, f_rx_search);
  fq_register_func(Rx_Receive, f_rx_receive);
  fq_register_func(CCA_Meas, f_cca_meas);

  txl_create(args.n_devs);
  rx_a = bs_calloc(args.n_devs, sizeof(rx_status_t));
  cca_a = bs_calloc(args.n_devs, sizeof(cca_status_t));
  for (uint d = 0; d < args.n_devs; d++) {
    rx_a[d].not_before = bs_calloc(args.n_devs, sizeof(bs_time_t));
  }
  if (!args.dont_dump) {
    open_dump_files(args.compare, args.stop_on_diff, args.dump_imm, args.s_id, args.p_id,
                    args.n_devs);
  }

  nbr_active_devs = args.n_devs;
  for (uint d = 0; (d < args.n_devs) && (nbr_active_devs > 0); d++) {
    handle_next_request(d);
  }
  while (nbr_active_devs > 0) {
    fq_find_next();
    current_time = fq_get_next_time();
    if (current_time >= args.sim_length) {
      bs_trace_raw(9, "main: @%"PRItime" simulation ended\n", args.sim_length);
      break;
    }
    fq_call_next();
  }
  return main_clean_up();
}
