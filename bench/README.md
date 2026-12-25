# Bench tests for the three-board AirWatch

Planned layout: three Seeed XIAO boards side by side on one carrier, one radio
job each. You manage it as one device: the main board does the logging,
uploads and updates for all three.

| Board | Listens to | Also does |
|---|---|---|
| XIAO ESP32-S3 (the current board) | 2.4 GHz Wi-Fi only (its Bluetooth goes off) | GPS, screen, button, alerts, logs, uploads, updates the other two |
| XIAO ESP32-S3 (new) | Bluetooth only, full time | sends what it hears to the main board |
| XIAO ESP32-C5 (new) | 5 GHz Wi-Fi only | sends what it hears to the main board |

These two sketches come first: each new board on its own, on USB, to prove it
does its job before anything is wired or built into the case. Neither one
transmits.

## 1. Bluetooth board: `ble_scanner/`

Alternates 30 s listening like the main board does today (30 ms of every
120 ms, the radio is shared with Wi-Fi) with 30 s listening full time, and
after each pair prints how many more devices and adverts full time heard.

Build with the same toolchain as the main firmware (core 3.3.13,
NimBLE-Arduino 2.6.0; see the main README's install commands):

```bash
arduino-cli compile --fqbn esp32:esp32:XIAO_ESP32S3 --upload -p PORT bench/ble_scanner
```

```bash
arduino-cli monitor -p PORT -c baudrate=115200
```

Look for lines like `full time heard 3.1x the devices`. Commands: `a` A/B
test on/off, `c` long range on/off, `v` print each new device, `h` help.

What it shares with the road firmware, and what it does not:
- the listening times of both halves are the road firmware's (main board 30 of
  120 ms, 45 with long range; Bluetooth board 100 of 100, 50 per radio mode
  with long range), copied by hand at the top of the sketch;
- `build_opt.h` is the Bluetooth board's (24 advert buffers) for both halves.
  The main board has the library's 8, so where adverts are dense the "like
  today" half hears a little more here than the main board does;
- nothing else is on the radio here. On the main board Wi-Fi listens the rest
  of the time and the channel changes every 250 ms; the "like today" figure is
  the best the shared radio can do, not a measurement of the main board;
- it counts adverts and addresses. It does not match signatures, and the road
  Bluetooth board's repeat filter and link are not in it.

## 2. 5 GHz board: `c5_5ghz/`

Fit a **dual-band 2.4/5 GHz** antenna first (the one in the box is 2.4 GHz
only). Cycles channels 36-48 and 149-165 (plus one radar-shared channel per
cycle), lists every network it hears, every device it sees talking to a
network, and names searched for. Makers seen on police gear in the logs
(Cradlepoint, Sierra AirLink, Axon, Motorola Solutions) are marked `<<`.
Every 10 s it prints a summary with frames per channel.

```bash
arduino-cli compile --fqbn esp32:esp32:XIAO_ESP32C5 --upload -p PORT bench/c5_5ghz
```

```bash
arduino-cli monitor -p PORT -c baudrate=115200
```

What to check:
- `5 GHz only: ESP_OK`, `listening: ESP_OK` and `channel 36 accepted` at start;
- your own router's 5 GHz network shows up with its channel;
- `frames per channel` counts on several channels (the channel switching works);
- `driver type mismatches`: if large, the driver mislabels frames (a reported
  C5 issue); the sketch reads the frame itself, so it still works.

Commands: `s` summary, `l36` stay on channel 36 (`l0` cycle again), `d` radar
channels on/off, `w200` 200 ms per channel, `v` new lines on/off, `r` clear.

What it shares with the road firmware, and what it does not:
- the same channels in the same order, 120 ms each, one radar channel per
  cycle, country US, and frames with a bad checksum left out;
- it does not have the road firmware's check for frames the driver announces
  without their contents (`airwatch_c5/airwatch_rx.h`), so a network that has
  gone can show a new signal strength here; use `airwatch_c5/` itself to
  measure that (section 3);
- `<<` marks four maker codes only, not the main board's signature tables, and
  no focus channel is ever asked for (on the road the main board asks for one
  while it follows a 5 GHz lead);
- `w` and `d` change the plan for the session: a result taken after either is
  not the road plan's.

## 3. The road firmware

`airwatch_bt/` and `airwatch_c5/` (next to `airwatch_v2/`) are the real
firmware for these two boards: they listen full time and send everything to
the main board over the link below. Their USB console prints the same kind of
summary as these sketches, so flashing them directly works as the bench test
too (main README: Three-board firmware).

Worth writing down from the bench, because nobody has measured them yet:

- **5 GHz, `driver check` in the summary.** The driver announces some frames
  without their contents. The board leaves one out only when both the driver's
  type and its length say it is empty. After ten minutes near busy 5 GHz
  networks:
  - `without contents` 0 and `shorter than announced` 0: nothing to do;
  - `without contents` about as high as all the frames: this driver never fills
    the length in, so the check does nothing (and drops nothing);
  - `without contents` well above `left out`: empty frames come under a normal
    type too. The rule in `airwatch_c5/airwatch_rx.h` can then be made stricter;
  - `other channel than tuned` more than a few per channel change: frames get
    the wrong channel in the logs, or the driver reports it wrong.
- **5 GHz, `c`: control frames.** Stay on a busy channel (`l36`) and type `c`.
  RTS and Block Ack frames name their sender, and are sent slowly enough to be
  readable when the data itself is not. If `RTS` and `Block Ack` stay at 0, the
  C5 does not deliver them and the idea is dead; if they count up, they may be
  worth passing on. `c` again switches it off. They are only counted.
- **Bluetooth, advert buffers.** In a crowded place compare `adverts/s heard`
  with a build whose `airwatch_bt/build_opt.h` says
  `...EVT_DISCARDABLE_COUNT=8` (the library's own number) instead of 24. A
  higher figure with 24 = adverts were being lost unseen. Check `free ... KB`
  too: 24 takes about 4 KB more. (More than 24 could block the Bluetooth
  controller; the build refuses it.)

## 4. The final build

Three boards side by side on one perfboard (a common 7 x 9 cm board fits): see
[docs/perfboard.md](../docs/perfboard.md) for the layout, the numbered wire list
and the steps. The links between the boards:

| From | To | What |
|---|---|---|
| main D8 (GPIO7) | C5 D7 (RX, GPIO12) | commands and updates to the 5 GHz board |
| C5 D6 (TX, GPIO11) | main D9 (GPIO8) | 5 GHz data to the main board |
| main D0 (GPIO1) | Bluetooth S3 D7 (RX, GPIO44) | commands and updates to the Bluetooth board |
| Bluetooth S3 D6 (TX, GPIO43) | main D10 (GPIO9) | Bluetooth data to the main board |

Plus 5 V and GND to each board from the rails. The main board's D6 stays unused.
