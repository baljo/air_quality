# Air quality v1.1.1

Target Photon 2 (p2), Particle Device OS 5.9.0.

## Remote reboot

Read bootCount from air_quality_diag on the connected device. Call the Particle
Cloud function air_quality_reboot with the exact argument `reboot:<bootCount>`,
e.g. `reboot:12` on boot 12. Particle Cloud authorization is required. The boot
number guards against stale retries and is public. Reuse the same argument for
a retry. Never fetch a new boot number to retry an ambiguous response.

A return value of 1 queues a reboot after at least two seconds, even if healthy.
This explicit command does not wait for the automatic 20-minute timeout.
Confirm a new bootCount and lastRecoveryReason of remote after reconnect.
A queued request is canceled if an update is detected or storage fails.

| Result | Meaning |
| --- | --- |
| -1 | Invalid argument or stale boot |
| -2 | Recovery storage unavailable |
| -3 | Incident budget exhausted or no reservation |
| -4 | Firmware update in progress |
| -5 | Already queued or recovery busy |

Remote resets share the three-reset incident limit with watchdog and automatic
recovery. They count toward incidentReboots and totalAutoReboots. The EEPROM
layout is unchanged. v1.1.0 cannot interpret the new remote reason code and
will enter storage_error if downgraded while that reason is stored.
No credentials are embedded in firmware.

## Recovery

- The application checks link, cloud connection, sample generation and JSON delivery
  every second using the 64-bit Device OS millisecond clock. The three-minute
  sampling cadence and 30-minute fan cleaning cadence are unchanged.
- At 15 minutes without progress, request a reconnect or restart the sensors once
  for that failure type. At 20 minutes without a valid sample, JSON acknowledgment,
  Wi-Fi or cloud connectivity, request a software reset. Whichever deadline
  expires first governs. With no success since boot, deadlines run from startup.
  A cloud outage can therefore also cause up to three reboots.
- The separate 120-second hardware watchdog protects setup and the application
  loop from hangs. Normal network loss does not stop watchdog refresh. Software
  recovery actions are deferred during a firmware update.
- Each boot reserves one automatic reset in mirrored, checksummed records at
  EEPROM offsets 0 and 128 (68 bytes each). Explicit resets consume it before
  reset. A watchdog or unclassified crash consumes it at the next boot. A
  recognized pin, power, brownout or update reset retains the previous count.
  A checksum detects damaged records. Nonblank unrecognized
  or inconsistent records cause storage_error and inhibit automatic resets.
  Check EEPROM compatibility with any previously installed application before use.
- After three resets the watchdog remains disarmed and software resets are
  blocked. Sampling and normal connection attempts continue. A hard freeze in
  lockout requires manual intervention. Power cycling alone does not clear
  the incident. Thirty minutes of uninterrupted connectivity, valid samples
  and acknowledged JSON deliveries clear it. A missed or rejected cycle breaks
  the healthy period. Lifetime counts remain.
- The cap applies to firmware-initiated resets and watchdog resets, not power
  losses, Device OS panics or external resets. Erasing EEPROM erases history.

## Measurements and diagnostics

The CSV field order and the original 19 JSON keys are unchanged.
air_quality_json adds sampleSeq (per boot), sampleUtc (Unix seconds), and bootId.
Compare bootId and sampleSeq to detect new samples even when values are constant.
Until the first complete sample the variable contains {}. A missing, nonfinite,
invalid or truncated reading retains the previous complete payload. A persistent
failure of one sensor therefore affects the whole batch. The JSON event is
acknowledged independently of CSV. An acknowledgment confirms Particle Cloud
delivery, not a Home Assistant poll.

Read air_quality_diag as a separate Particle string variable. It is refreshed
locally, without extra event traffic. UTC values are zero when time is unavailable.
Ages are seconds, or -1 before success. Wi-Fi RSSI is dBm (0 when disconnected),
quality is percent (-1 unavailable), and memory is in bytes. Disconnect counts
track observed transitions, so very brief outages may be missed. Disconnect,
publish, sensor error and retry counters are per boot. Boot, incident, automatic
reset and watchdog counts are persisted. lastResetReason is the numeric Device OS
reason. lastRecoveryUtc for a watchdog is recorded at the next startup if time is
valid. The last software recovery snapshot includes free memory, sequence, RSSI,
ACK age and faultFlags (bits 0 Wi-Fi, 1 cloud, 2 sample failed, 3 publish failed).
A hardware freeze cannot write a new snapshot.

## Verification

Run the portable policy test and the mock Device OS test with a C++14 host compiler.
The simulation includes the manager directly. Only use its mock header on the host.

```sh
c++ -std=c++14 tests/recovery_test.cpp -o recovery_test
./recovery_test
c++ -std=c++14 -Itests/sim tests/sim/test.cpp -o recovery_sim
./recovery_sim
```

Keep the tests outside src. Before deployment, bench-test a headless boot, valid
readings from all sensors, an access point outage, restoration after lockout,
loss of acknowledgments, actual watchdog expiry and reset attribution. Check
the two cloud variables and both event formats. Do not induce a freeze on a
production device.
