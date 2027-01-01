#pragma once
#include "Particle.h"
#include "RecoveryPolicy.h"

namespace aq {
constexpr char VERSION[] = "1.1.1";
uint32_t utcNow();

class RecoveryManager {
public:
    void begin();
    void service(void (*restartSensors)());
    void reject(bool sen, bool scd, bool gas, bool formatting = false);
    void submit(const char* json, const char* csv, uint32_t timestamp);
    uint32_t nextSequence() const { return seq + 1; }
    uint32_t bootId() const { return record.boots; }
private:
    struct Snapshot { uint32_t utc, freeBytes, sequence, flags; int32_t rssi; };
    Snapshot history[12] = {};
    unsigned head = 0;
    Policy policy;
    Record record;
    bool writable = true, armed = false, wifi = false, cloud = false, pending = false;
    bool csvPending = false, refreshing = false;
    uint64_t checked = 0, lastHistory = 0, sent = 0;
    uint32_t seq = 0, sampleUtc = 0, publishUtc = 0, wifiDrops = 0, cloudDrops = 0;
    uint32_t senErrors = 0, scdErrors = 0, gasErrors = 0, formatErrors = 0;
    uint32_t failures = 0, csvFailures = 0, retries = 0;
    int rssi = 0, quality = -1;
    particle::Future<bool> jsonFuture, csvFuture;
    char diagnostic[1025] = "{}";
    uint64_t remoteDue = 0;
    bool resetting = false;
    int requestReboot(String command);
    void load();
    bool commit();
    void arm();
    void poll(uint64_t now);
    void snapshot(uint64_t now, bool force);
    void render(uint64_t now);
    void remember(Reason why, uint64_t now);
};
} // namespace aq
