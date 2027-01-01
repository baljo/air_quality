// Host-only policy tests. No Particle runtime, device, or network required.
#include "../src/RecoveryPolicy.h"
#include <assert.h>
#include <stdio.h>
using namespace aq;

int main() {
    // The Device OS millisecond clock is 64-bit. Cross the 32-bit boundary.
    const uint64_t base = 0xffffffffULL - 1000;
    Reason causes[] = {WIFI_DOWN,CLOUD_DOWN,SENSOR,PUBLISH};
    for (Reason cause : causes) {
        Policy p;
        p.begin(base);
        for (unsigned sec = 1; sec <= 1200; ++sec) {
            uint64_t t = base + sec * 1000;
            if (!(sec % 180)) {
                p.measurement(t, cause != SENSOR);
                p.publication(t, false);
            }
            p.tick(t, cause != WIFI_DOWN, cause == SENSOR || cause == PUBLISH);
            assert(p.fault(t, SOFT_MS) == (sec >= 900 ? cause : NONE));
            assert(p.fault(t, RESET_MS) == (sec >= 1200 ? cause : NONE));
        }
    }

    Record r;
    r.boot(false, true, 0);
    assert(r.reserved && !r.used);
    r.charge(CLOUD_DOWN, 1200);
    r.boot(false, false, 1201); // planned reset, already charged
    assert(r.used == 1 && r.reserved);
    r.boot(true, false, 1400);
    assert(r.used == 2 && r.watchdogs == 1);
    r.boot(false, true, 1500); // power cycle must not clear budget
    assert(r.used == 2 && r.reserved);
    r.charge(SENSOR, 2700);
    r.boot(false, false, 2701);
    assert(r.locked() && !r.reserved && r.total == 3 && r.incidents == 1);
    for (int i=0; i<10; ++i) {
        r.charge(PUBLISH, 3000);
        r.boot(true, false, 3000);
        assert(r.locked() && r.total == 3 && !r.reserved);
    }
    r.checksum = r.hash();
    assert(r.valid());
    Record broken = r;
    broken.used = 0;
    assert(!broken.valid());

    Policy p;
    p.begin(base);
    for (unsigned sec=0; sec<=2400; ++sec) {
        uint64_t t = base + sec * 1000;
        if (!(sec % 180)) {
            p.measurement(t, true);
            p.publication(t, true);
        }
        p.tick(t, true, sec != 599);
        assert(p.recovered(t) == (sec >= 2400));
        assert(p.fault(t, RESET_MS) == NONE);
    }
    r.recover();
    assert(!r.locked() && r.reserved && r.total == 3);
    r.boot(false, false, 5000); // unclassified crash consumes a reservation
    assert(r.used == 1 && r.incidents == 2 && r.total == 4);
    p.measurement(base + 2401000, false);
    assert(!p.recovered(base + 2401000));
    puts("PASS: deadlines, rollover, mixed resets, persistent cap, checksum, 30 min rearm");
}
