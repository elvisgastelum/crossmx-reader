# Clock log

The clock log records how far the X4 clock drifts and how fast the battery
drains in sleep. It is the data for a later automatic drift correction, which
does not exist yet. It is written only on an X4 with the Keep clock during sleep setting on.

Code: `power/DriftLog.h` (the format and the file) and `power/ClockLog.h` (which
lines a sleep and a wake add).

## Files

- `/.crosspoint/clock_drift.jsonl`: the current file.
- `/.crosspoint/clock_drift_old.jsonl`: the one older file.

Each file holds up to 64 KB. When the next lines do not fit, the current file
replaces the older one and a new file starts. Deleting either file is safe; only
its history is lost.

## Privacy

The file is never uploaded. No sync or stats upload reads it. It holds no Wi-Fi
name or password, no account, no book title or path, and no device ID.

## Format

One JSON object per line, oldest first. Times are UTC epoch seconds. Unknown
values are left out of the line.

A reader skips any line whose `v` it does not know, and any line that is not
valid JSON. A power cut can leave one unfinished line at the end.

```json
{"v":1,"ev":"sleep","dev":1797512400,"since_h":0,"bat":67,"mv":3850,"temp":31.4,"cal":3600000,"fw":"1.2.3"}
{"v":1,"ev":"wake","dev":1797516000,"since_h":1,"bat":66,"mv":3846,"temp":24.1,"cal":3590000,"bat_used":1,"bat_h":1,"fw":"1.2.3"}
{"v":1,"ev":"sync","dev":1797516000,"since_h":1,"real":1797516180,"drift_s":180,"drift_min_h":3,"fw":"1.2.3"}
```

These lines say: the last sync and sleep were at 13:00 with 67%, the wake was
at 14:00 with 66%, and the sync at real time 14:03. The clock lost 3 minutes
per hour, and the sleep used 1% per hour.

| Field | Events | Meaning |
| --- | --- | --- |
| `v` | all | Format version. Now 1. |
| `ev` | all | `sleep` (sleep start), `wake`, or `sync`. |
| `dev` | all | Device time. At a sync, it is taken before the correction. |
| `since_h` | all | Hours since the last sync, by the device clock. Missing when there was no sync since the clock last lost its time. |
| `real` | sync | Real time from the network. |
| `drift_s` | sync | Real minus device time, in seconds. Positive means the device clock is slow. Missing at the first sync, because there was no right time to drift from. |
| `drift_min_h` | sync | Drift in minutes per hour since the last sync. |
| `bat` | sleep, wake | Battery level, %. |
| `mv` | sleep, wake | Battery voltage, millivolts. |
| `temp` | sleep, wake | Chip temperature, °C. |
| `cal` | sleep, wake | Slow-clock calibration value of the chip. The `sleep` line has it at sleep, the `wake` line at wake. |
| `bat_used` | wake | % used in the sleep that just ended. Negative when the battery charged. |
| `bat_h` | wake | `bat_used` per hour of sleep. |
| `fw` | all | Firmware version, at most 95 characters. |

After a very short sleep or sync interval, the per-hour values are rough,
because the battery moves in whole percents.

## How it is written

The lines of one wake are written together when the next sleep starts, before
the battery can be cut: the wake, every sync made while awake, and the sleep. It
is one SD write, or more when there are over 4 lines. A timer wake every 3 hours
adds one `wake` and one `sleep` line. When that wake also runs a silent
sync (see [../hooks/sleep.md](../hooks/sleep.md#silent-sync-apc-11-sv2-20)), it
adds a `wake`, a `sync` and a `sleep` line. The `wake` line is taken before the
sync. A silent sync that gets no network time has no line of its own.

The write happens only while Wi-Fi and Bluetooth are off. Lines not written yet
stay in RTC memory, which survives a restart: a Wi-Fi screen can restart the
device. A power loss drops them. When 4 lines wait and cannot be written, new
ones are lost.

The syncs come from the corrections that `time/StepLog.h` keeps, so every
successful sync gets its line, whatever screen started it.

## On the Clock screen

Settings > System > Clock shows the last sync and the last sleep from this log,
in two small lines under the list. `clockLog::summary()` reads the two files,
then the lines waiting in RTC memory, then the syncs that have no line yet. It
writes nothing. A line without data is not drawn, and with the setting off both
lines are hidden. "Last sleep" is the sleep since the last wake.

## Copy the log

1. **SD card.** Power off the device and put the card in a computer. Show hidden
   files; the folder name starts with a dot. Copy the two files from
   `.crosspoint`.
2. **File Transfer.** In Settings, turn on "Show Hidden Files". Open File
   Transfer from Home and open the address it shows in a browser. Open the
   `.crosspoint` folder and download the file. Turn the setting off again if
   you want.

WebDAV never shows this folder.
