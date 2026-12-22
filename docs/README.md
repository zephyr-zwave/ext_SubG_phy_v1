# ext_SubG_phy_v1

Physical layer simulation for [BabbleSim](https://babblesim.github.io/) of the bands under 1 GHz,
made for Z-Wave (ITU-T G.9959). It is to these what `ext_2G4_phy_v1` is to the 2.4 GHz band:
devices connect to it, and it simulates who receives what from whom, with a channel model for the
attenuation between devices and a modem model for each receiver.

It needs these components besides BabbleSim's own libUtilv1, libPhyComv1 and libRandv2:

* [ext_SubG_libPhyComv1](https://github.com/Yagoor/ext_SubG_libPhyComv1): communication with the
  devices. Its README describes the protocol, and lists all components
* [ext_SubG_channel_multiatt](https://github.com/Yagoor/ext_SubG_channel_multiatt)
* [ext_SubG_modem_ZWave_simple](https://github.com/Yagoor/ext_SubG_modem_ZWave_simple)
* [ext_SubG_device_script](https://github.com/Yagoor/ext_SubG_device_script), only for the tests

## Use

From `bin/`: `./bs_SubG_phy_v1 -s=<sim id> -D=<number of devices> [-sim_length=<us>]`

The options are those of the 2.4 GHz phy; run it with `--help` for all of them. The main ones:

| Option | Default | |
|---|---|---|
| `-p_id` | SubG | Name of the phy; devices must use the same |
| `-rs` | 0xFFFF | Random seed. The same one gives the same result |
| `-channel`, `-argschannel` | multiatt | Channel model and its options |
| `-defmodem`, `-argsdefmodem` | ZWave_simple | Modem model of all devices and its options |
| `-modem<nbr>`, `-argsmodem<nbr>` | | Modem model of one device and its options |
| `-nodump`, `-dump_imm` | | Do not write the result files, or write them line by line |
| `-c`, `-stop_on_diff` | | Compare with the files of the last run, and exit with 1 if different |
| `-crcerr_data` | | Give devices also the packets which came with errors |

Options of a model go after its `-args...`, and end at the next one of these or at `-argsmain`.

The activity of each device is in `results/<sim id>/d_<p_id>_<device>.{Tx,Rx,CCA,ModemRx}.csv`.

## Design

The phy keeps one pending event per device, and always runs the earliest. In the same microsecond
transmissions start first, then receivers and measurements act, and transmissions end last.

* `pSubG_main.c`: event loop, and the state of transmissions, receptions and measurements
* `pSubG_func_queue.c`: queue of events
* `pSubG_tx_list.c`: transmissions on air
* `pSubG_channel_and_modem.c`: loads and calls the models, whose interfaces are in `channel_if.h`
  and `modem_if.h`
* `pSubG_dump.c`: result files

It differs from the 2.4 GHz phy in what Z-Wave needs, and in the cost of it:

* A receiver may hop over several channels. Hops are not events: each time a transmission starts
  or ends the phy works out when each receiver finds its preamble. An idle network costs nothing.
* A transmission may repeat its packet, so that a beam of a second is one transaction.
* Bit errors are not drawn every microsecond but at once for as long as conditions do not change.

Limits: conditions do not change during a packet unless a transmission starts or ends; bit errors
are not put in the received packet (it is either right or has an error); there is no propagation
delay.

## Building and testing

With the components in the `components` folder of BabbleSim, the usual `make everything` builds
all of them. `test/build.sh <output path>` does the same out of tree, and also works where gcc
cannot build for 32 bits, like Linux on arm64: BabbleSim builds some libraries for 32 bits too, and
the script builds those for 64 bits instead. On arm64 `ext_libCryptov1` still fails, which make
reports and ignores: nothing here uses it.

```
test/build.sh /tmp/bsim && test/run_tests.sh /tmp/bsim
```

The tests check the exchange of frames at all data rates, cut links, interference and collisions,
clear channel assessment, beams, sensitivity, and that a seed always gives the same result.

## Attribution

Derived from BabbleSim's [ext_2G4_phy_v1](https://github.com/BabbleSim/ext_2G4_phy_v1), Copyright
Oticon A/S, licensed under Apache-2.0, as this is: see [LICENSE](LICENSE).
