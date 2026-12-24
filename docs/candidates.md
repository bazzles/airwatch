# Signatures being watched

Candidates that are not alerting yet: re-check them with **Backtest a
signature** (the review page's Signature finder, or the assistant's `backtest`
tool) as drives come in, and promote one only when its numbers hold up. Counts
are encounters (presses within 2 minutes that say the same are one).

| Candidate | Backtest | Dec 24, 2026 | Why it's watched |
|---|---|---|---|
| HP Bluetooth service data `FDF7:01DA` | Bluetooth service data, exact | police 5 of 25 (3 that nothing else caught), "nothing there" 0 of 13, background samples 5 of 268 | ~10x more common at police sightings. HP makes in-car printers. The plain `FDF7` service is everywhere (201 of 268 samples). |
| Knox Company `40:ED:98` | Address, prefix | police 1 of 25, samples 1 of 268 | Vehicle key vaults. Fire and EMS carry them too. |

Promote one (as MAYBE first) when it has 3+ drives at police sightings, few or
no "nothing there" presses, and a low rate in the full record (stays per hour).

## Checked and kept (the backtester disagreed with a review)

- **CalAmp `00:0A:99`:** police 5 of 25 (3 new), "nothing there" 0, samples
  13 of 268. About 4x more common at police sightings: kept as MAYBE.

## The 2.4 GHz plan at highway speed (Dec 24, 2026)

`tools/sched_sim.py`'s model for 1, 2 and 3.5 s passes (a car passed at
highway speed), weighted by where routers sit on the owner's drives (88% on
1 / 6 / 11, ~5% on 3 / 9). Heard at least once:

| Plan | 1 s | 2 s | 3.5 s | on 3 / 9 at 2 s |
|---|---|---|---|---|
| Three-board, now (14 stops x 150 ms) | 0.91 | 0.98 | 1.00 | 0.87 |
| Same stops x 130 ms | 0.91 | 0.98 | 1.00 | 0.87 |
| 1 / 6 / 11 only x 150 ms | 0.91 | 0.96 | 0.98 | 0.49 |
| One-board, now (14 stops x 250 ms, Bluetooth sharing) | 0.80 | 0.94 | 0.99 | 0.66 |
| One-board, 14 stops x 150 ms | 0.82 | 0.96 | 0.99 | 0.75 |
| One-board, 1 / 6 / 11 only x 150 ms | 0.85 | 0.94 | 0.97 | 0.39 |

Neither shorter stops nor fewer channels gain more than a couple of points,
and dropping 3 / 9 halves the odds for routers there. The channel sweep is
not what misses police at highway speed: most misses had nothing police-type
heard at all (5 GHz-only routers on a one-board car, range, devices that
match no signature). No plan change.
