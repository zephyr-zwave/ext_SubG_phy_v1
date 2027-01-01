/*
 * Copyright 2018 Oticon A/S
 * Copyright (c) 2026-2027 Yago Fontoura do Rosario <yago.rosario@hotmail.com.br>
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/**
 * @file
 * @brief Command line arguments of the phy (derived from ext_2G4_phy_v1).
 */
#ifndef PSUBG_ARGS_H
#define PSUBG_ARGS_H

#include "bs_types.h"
#include "bs_cmd_line_typical.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct{
  unsigned int n_devs;
  ARG_S_ID
  ARG_P_ID
  bs_time_t sim_length;
  bool dont_dump;
  bool dump_imm;
  bool crcerr_data;
  bool compare;
  bool stop_on_diff;
  ARG_VERB
  ARG_SEED

  char **channel_argv;
  char **defmodem_argv;
  uint channel_argc;
  uint defmodem_argc;
  char *channel_name;
  char *defmodem_name;

  char **modem_name;
  char ***modem_argv;
  uint *modem_argc;
} pSubG_args_t;

void pSubG_argsparse(int argc, char *argv[], pSubG_args_t *args);

void pSubG_clear_args_struct(pSubG_args_t *args);
#ifdef __cplusplus
}
#endif

#endif
