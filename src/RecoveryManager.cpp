#include "RecoveryManager.h"
#include <cstring>
#include <cmath>

namespace aq {
namespace {
constexpr int SLOT = 128;
static_assert(sizeof(Record) <= SLOT, "EEPROM slot too small");
bool blank(const Record& r) {
    for (size_t i = 0; i < sizeof(r); ++i)
        if (reinterpret_cast<const unsigned char*>(&r)[i] != 0xff) return false;
    return true;
}
const char* reasonName(Reason why) {
    const char* names[] = {"none","wifi","cloud","sensor","publish","watchdog","unexpected","storage","remote"};
    return names[why];
}
const char* boolean(bool b) { return b ? "true" : "false"; }
}

uint32_t utcNow() { return Time.isValid() ? uint32_t(Time.now()) : 0; }

void RecoveryManager::load() {
    // Refuse to overwrite unknown EEPROM data or unlock on a damaged mirror.
    Record a, b;
    if (EEPROM.length() < SLOT + sizeof(b)) { writable = false; return; }
    EEPROM.get(0, a);
    EEPROM.get(SLOT, b);
    if (blank(a) && blank(b)) return;
    if (a.valid() && b.valid() && !memcmp(&a, &b, sizeof(a))) record = a;
    else writable = false;
}

bool RecoveryManager::commit() {
    if (!writable) return false;
    ++record.generation;
    record.checksum = record.hash();
    for (int addr = 0; addr <= SLOT; addr += SLOT) {
        EEPROM.put(addr, record);
        Record readback;
        EEPROM.get(addr, readback);
        if (memcmp(&readback, &record, sizeof(record))) {
            writable = false;
            Log.error("Recovery storage verification failed");
            return false;
        }
    }
    return true;
}

void RecoveryManager::arm() {
    if (!writable || record.locked() || !record.reserved || armed) return;
    particle::WatchdogConfiguration config;
    config.timeout(120000).capabilities(particle::WatchdogCap::RESET);
    armed = particle::Watchdog.init(config) == 0 && particle::Watchdog.start() == 0;
    if (!armed) Log.error("Hardware watchdog unavailable");
}

void RecoveryManager::begin() {
    policy.begin(System.millis());
    load();
    int cause = System.resetReason();
    bool external = cause == RESET_REASON_PIN_RESET || cause == RESET_REASON_POWER_DOWN ||
                    cause == RESET_REASON_POWER_BROWNOUT || cause == RESET_REASON_UPDATE;
    record.boot(cause == RESET_REASON_WATCHDOG, external, utcNow());
    if (commit()) arm();
    wifi = WiFi.ready();
    cloud = Particle.connected();
    render(System.millis());
    if (!Particle.variable("air_quality_diag", diagnostic)) Log.error("Diagnostics registration failed");
    if (!Particle.function("air_quality_reboot", &RecoveryManager::requestReboot, this))
        Log.error("Reboot function registration failed");
    Log.info("Air quality %s boot=%lu reset=%d used=%lu", VERSION,
             (unsigned long)record.boots, cause, (unsigned long)record.used);
}

int RecoveryManager::requestReboot(String command) {
    // Bind retries to one boot. The cloud callback runs on the application thread.
    char expected[24];
    snprintf(expected, sizeof(expected), "reboot:%u", unsigned(record.boots));
    if (command.length() != strlen(expected) || command != expected) return -1;
    if (!writable) return -2;
    if (record.locked() || !record.reserved) return -3;
    if (System.updateStatus() == SYSTEM_UPDATE_STATUS_IN_PROGRESS) return -4;
    if (remoteDue || resetting || refreshing) return -5;
    // Allow time for the cloud reply. Only service() charges the shared budget.
    remoteDue = System.millis() + 2000;
    return 1;
}

void RecoveryManager::reject(bool sen, bool scd, bool gas, bool formatting) {
    senErrors += sen;
    scdErrors += scd;
    gasErrors += gas;
    formatErrors += formatting;
    policy.measurement(System.millis(), false);
    Log.warn("Rejected sample sen=%d scd=%d gas=%d format=%d", sen, scd, gas, formatting);
}

void RecoveryManager::submit(const char* json, const char* csv, uint32_t timestamp) {
    ++seq;
    sampleUtc = timestamp;
    sent = System.millis();
    policy.measurement(sent, true);
    if (!Particle.connected()) {
        ++failures;
        policy.publication(sent, false);
        return;
    }
    // Confirm JSON independently of the legacy CSV event. Never wait in loop().
    jsonFuture = Particle.publish("air_quality_json", json, PRIVATE, WITH_ACK);
    pending = true;
    csvFuture = Particle.publish("air_quality", csv, PRIVATE, WITH_ACK);
    csvPending = true;
}

void RecoveryManager::poll(uint64_t now) {
    if (!pending && !csvPending) return;
    const bool expired = now - sent >= 60000;
    if (pending && (expired || jsonFuture.isDone())) {
        bool ok = jsonFuture.isDone() && jsonFuture.isSucceeded() && jsonFuture.result();
        pending = false;
        policy.publication(now, ok);
        if (ok) publishUtc = utcNow();
        else ++failures;
    }
    if (csvPending && (expired || csvFuture.isDone())) {
        if (!csvFuture.isDone() || !csvFuture.isSucceeded() || !csvFuture.result()) ++csvFailures;
        csvPending = false;
    }
}

void RecoveryManager::snapshot(uint64_t now, bool force) {
    if (!force && head && now - lastHistory < MINUTE_MS) return;
    lastHistory = now;
    if (wifi) {
        auto signal = WiFi.RSSI();
        rssi = int(signal);
        float q = signal.getQuality();
        quality = std::isfinite(q) && q >= 0 && q <= 100 ? int(q) : -1;
    } else { quality = -1; rssi = 0; }
    uint32_t flags = wifi | (cloud << 1) | (policy.failedSample << 2) | (policy.failedPublish << 3);
    history[head++ % 12] = {utcNow(), uint32_t(System.freeMemory()), seq, flags, rssi};
}

void RecoveryManager::remember(Reason why, uint64_t now) {
    snapshot(now, true);
    const auto& last = history[(head - 1) % 12];
    record.faultUtc = last.utc;
    record.faultFree = last.freeBytes;
    record.faultSeq = last.sequence;
    record.faultFlags = last.flags;
    record.faultAge = uint32_t((now - policy.ack) / 1000);
    // Keep signal from the most recent connected interval, even after Wi-Fi loss.
    for (unsigned i = 0; i < 12; ++i) {
        const auto& s = history[(head + 11 - i) % 12];
        if (s.flags & 1) { record.faultRssi = s.rssi; break; }
    }
    Log.warn("Recovery: %s", reasonName(why));
}

void RecoveryManager::service(void (*restartSensors)()) {
    if (refreshing || resetting) return;
    const uint64_t now = System.millis();
    if (now - checked < 1000) return;
    checked = now;
    refreshing = true;
    if (armed) particle::Watchdog.refresh();
    poll(now);
    const bool oldWifi = wifi, oldCloud = cloud;
    wifi = WiFi.ready();
    cloud = Particle.connected();
    wifiDrops += oldWifi && !wifi;
    cloudDrops += oldCloud && !cloud;
    policy.tick(now, wifi, cloud);
    snapshot(now, oldWifi != wifi || oldCloud != cloud);
    if (oldWifi && !wifi) record.faultRssi = history[(head + 10) % 12].rssi;

    if (record.used && writable && policy.recovered(now)) {
        record.recover();
        if (commit()) arm();
    }
    const Reason soft = policy.fault(now, SOFT_MS);
    const Reason hard = policy.fault(now, RESET_MS);
    if (soft == NONE) policy.attempted = NONE;
    bool updating = System.updateStatus() == SYSTEM_UPDATE_STATUS_IN_PROGRESS;
    // Cancel a queued request if OTA starts. Never replay it after the update.
    if (updating || !writable || record.locked()) remoteDue = 0;
    const Reason resetReason = remoteDue ? (now >= remoteDue ? REMOTE : NONE) : hard;
    if (!updating && resetReason != NONE && writable && !record.locked() && record.reserved) {
        remoteDue = 0;
        remember(resetReason, now);
        record.charge(resetReason, utcNow());
        if (commit()) {
            resetting = true;
            System.reset(RESET_NO_WAIT);
        }
    } else if (!updating && !remoteDue && soft != NONE && soft != policy.attempted) {
        // One non-destructive recovery per fault, even in reboot lockout.
        policy.attempted = soft;
        ++retries;
        if (soft == SENSOR) restartSensors();
        else {
            if (!wifi) WiFi.connect();
            else if (cloud) Particle.disconnect(CloudDisconnectOptions().reconnect(true));
            Particle.connect();
        }
    }
    render(now);
    refreshing = false;
}

void RecoveryManager::render(uint64_t now) {
    const bool locked = record.locked() || !writable;
    const char* state = !writable ? "storage_error" : locked ? "locked" :
        policy.healthy(now,wifi,cloud) ? (record.used ? "recovering" : "healthy") :
        policy.fault(now, SOFT_MS) != NONE ? "retrying" :
        now - policy.start < 4 * MINUTE_MS && !seq ? "starting" : "degraded";
    char out[sizeof(diagnostic)];
    const int n = snprintf(out, sizeof(out),
        "{\"firmware\":\"%s\",\"uptimeSec\":%u,\"bootCount\":%u,\"lastResetReason\":%d,"
        "\"wifi\":%s,\"cloud\":%s,\"wifiRSSI\":%d,\"wifiQuality\":%d,"
        "\"wifiDisconnects\":%u,\"cloudDisconnects\":%u,\"freeMemory\":%u,"
        "\"sampleSeq\":%u,\"lastSampleUtc\":%u,\"lastPublishUtc\":%u,"
        "\"sampleAgeSec\":%d,\"publishAgeSec\":%d,\"publishFailures\":%u,\"csvFailures\":%u,"
        "\"sen5xErrors\":%u,\"scd41Errors\":%u,\"gasErrors\":%u,\"formatErrors\":%u,"
        "\"incidentCount\":%u,\"incidentReboots\":%u,\"totalAutoReboots\":%u,\"watchdogResets\":%u,"
        "\"lastRecoveryReason\":\"%s\",\"lastRecoveryUtc\":%u,\"recoveryState\":\"%s\","
        "\"recoveryLocked\":%s,\"watchdogArmed\":%s,\"softRetries\":%u,"
        "\"faultUtc\":%u,\"faultRssi\":%d,\"faultFree\":%u,\"faultSeq\":%u,\"faultFlags\":%u,\"faultAckAge\":%u}",
        VERSION, unsigned(now/1000), unsigned(record.boots), System.resetReason(),
        boolean(wifi), boolean(cloud), rssi, quality, unsigned(wifiDrops), unsigned(cloudDrops),
        unsigned(System.freeMemory()), unsigned(seq), unsigned(sampleUtc), unsigned(publishUtc),
        policy.sampled ? int((now-policy.sample)/1000) : -1,
        policy.delivered ? int((now-policy.ack)/1000) : -1, unsigned(failures), unsigned(csvFailures),
        unsigned(senErrors), unsigned(scdErrors), unsigned(gasErrors), unsigned(formatErrors),
        unsigned(record.incidents), unsigned(record.used), unsigned(record.total), unsigned(record.watchdogs),
        reasonName(Reason(record.reason)), unsigned(record.recoveryUtc), state, boolean(locked), boolean(armed),
        unsigned(retries), unsigned(record.faultUtc), int(record.faultRssi), unsigned(record.faultFree),
        unsigned(record.faultSeq), unsigned(record.faultFlags), unsigned(record.faultAge));
    if (n > 0 && size_t(n) < sizeof(diagnostic)) memcpy(diagnostic, out, n + 1);
    else Log.error("Diagnostic buffer too small");
}
} // namespace aq
