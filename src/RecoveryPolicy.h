#pragma once
#include <stdint.h>

namespace aq {
constexpr uint64_t MINUTE_MS = 60000;
constexpr uint64_t SOFT_MS = 15 * MINUTE_MS;
constexpr uint64_t RESET_MS = 20 * MINUTE_MS;
constexpr uint64_t STABLE_MS = 30 * MINUTE_MS;
constexpr uint32_t MAX_RESETS = 3;
enum Reason : uint32_t { NONE, WIFI_DOWN, CLOUD_DOWN, SENSOR, PUBLISH, FROZEN, UNEXPECTED, STORAGE, REMOTE };

// Plain data, shared by the device and host tests. One reservation covers either
// an unannounced freeze or the next explicit software reset, never both.
struct Record {
    uint32_t magic = 0x41510110, generation = 0, boots = 0, incidents = 0;
    uint32_t used = 0, reserved = 0, total = 0, watchdogs = 0;
    uint32_t reason = NONE, recoveryUtc = 0, faultUtc = 0;
    int32_t faultRssi = 0;
    uint32_t faultFree = 0, faultSeq = 0, faultFlags = 0, faultAge = 0;
    uint32_t checksum = 0;

    void charge(Reason why, uint32_t utc) {
        if (used >= MAX_RESETS) return;
        if (!used) ++incidents;
        ++used;
        ++total;
        if (why == FROZEN) ++watchdogs;
        reason = why;
        recoveryUtc = utc;
        reserved = 0;
    }
    void boot(bool wdt, bool knownExternal, uint32_t utc) {
        ++boots;
        if (reserved && (wdt || !knownExternal)) charge(wdt ? FROZEN : UNEXPECTED, utc);
        reserved = used < MAX_RESETS;
    }
    bool locked() const { return used >= MAX_RESETS; }
    void recover() { used = 0; reserved = 1; }
    uint32_t hash() const {
        const auto* bytes = reinterpret_cast<const unsigned char*>(this);
        uint32_t v = 2166136261u;
        for (unsigned i = 0; i < sizeof(Record) - sizeof(checksum); ++i)
            v = (v ^ bytes[i]) * 16777619u;
        return v;
    }
    bool valid() const {
        return magic == 0x41510110 && used <= MAX_RESETS && reserved <= 1 &&
               used + reserved <= MAX_RESETS && reason <= REMOTE && hash() == checksum;
    }
};
static_assert(sizeof(Record) == 17 * sizeof(uint32_t), "Unexpected EEPROM layout");

struct Policy {
    uint64_t start = 0, sample = 0, ack = 0, wifiGood = 0, cloudGood = 0, stableSince = 0;
    bool sampled = false, delivered = false, stable = false;
    bool failedSample = false, failedPublish = false;
    Reason attempted = NONE;
    void begin(uint64_t now) { start = sample = ack = wifiGood = cloudGood = now; }
    void measurement(uint64_t now, bool ok) {
        failedSample = !ok;
        if (ok) { sample = now; sampled = true; }
        else stable = false;
    }
    void publication(uint64_t now, bool ok) {
        failedPublish = !ok;
        if (ok) { ack = now; delivered = true; }
        else stable = false;
    }
    bool healthy(uint64_t now, bool wifi, bool cloud) const {
        return wifi && cloud && sampled && delivered && !failedSample && !failedPublish &&
               now - sample < 5 * MINUTE_MS && now - ack < 5 * MINUTE_MS;
    }
    void tick(uint64_t now, bool wifi, bool cloud) {
        if (wifi) wifiGood = now;
        if (cloud) cloudGood = now;
        if (!healthy(now, wifi, cloud)) stable = false;
        else if (!stable) { stable = true; stableSince = now; }
    }
    bool recovered(uint64_t now) const { return stable && now - stableSince >= STABLE_MS; }
    Reason fault(uint64_t now, uint64_t limit) const {
        if (now - wifiGood >= limit) return WIFI_DOWN;
        if (now - cloudGood >= limit) return CLOUD_DOWN;
        if (now - sample >= limit) return SENSOR;
        if (now - ack >= limit) return PUBLISH;
        return NONE;
    }
};
} // namespace aq
