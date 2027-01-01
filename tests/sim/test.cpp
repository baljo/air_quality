#include "../../src/RecoveryManager.cpp"
using namespace aq;
int attempts=0;
void sensors(){++attempts;}
void boot(RecoveryManager& m,int reason){
    System.ms=0; System.cause=reason; particle::Watchdog.armed=false;
    m=RecoveryManager(); m.begin();
}
void run(RecoveryManager& m,unsigned seconds,bool good){
    for(unsigned i=0;i<seconds;++i){
        System.ms+=1000;
        if(System.ms%180000==0){
            if(good)m.submit("{}","csv",utcNow());else m.reject(false,true,false);
        }
        m.service(sensors);
        assert(strlen(Particle.diag)<1024);
    }
}
int main(){
    RecoveryManager m;
    Particle.up=WiFi.online=false;
    boot(m,RESET_REASON_POWER_DOWN);
    assert(particle::Watchdog.armed);
    run(m,1199,true); assert(!System.resets);
    run(m,1,true); assert(System.resets==1);
    boot(m,99); assert(particle::Watchdog.armed);
    boot(m,RESET_REASON_WATCHDOG); assert(particle::Watchdog.armed);
    Particle.up=WiFi.online=true;Particle.hang=true;
    run(m,1200,true); assert(System.resets==2);
    boot(m,99); assert(!particle::Watchdog.armed);
    run(m,7200,true); assert(System.resets==2);
    puts(Particle.diag);
    Particle.hang=false;
    // The simulated future resolves in the same tick as submit at 7380.
    run(m,1979,true); assert(!particle::Watchdog.armed);
    run(m,1,true); assert(particle::Watchdog.armed);
    puts(Particle.diag);
    run(m,1200,false); assert(attempts==1 && System.resets==3);
    boot(m,99); System.ota=SYSTEM_UPDATE_STATUS_IN_PROGRESS;
    run(m,1800,false);assert(System.resets==3);
    EEPROM.data[0]^=1;System.ota=0;boot(m,99);
    assert(!particle::Watchdog.armed);run(m,2000,false);assert(System.resets==3);
    puts(Particle.diag);
    assert(Particle.reboot("reboot:1")==-2);

    EEPROM=Store(); System.resets=0;
    boot(m,RESET_REASON_UPDATE);
    assert(Particle.reboot("reboot")==-1);
    assert(Particle.reboot("reboot:1 extra")==-1);
    assert(Particle.reboot("reboot:1")==1);
    assert(Particle.reboot("reboot:1")==-5);
    run(m,1,true); assert(!System.resets);
    System.ota=SYSTEM_UPDATE_STATUS_IN_PROGRESS;
    run(m,2,true); assert(Particle.reboot("reboot:1")==-4);
    System.ota=0; run(m,3,true); assert(!System.resets);
    assert(Particle.reboot("reboot:1")==1);
    run(m,2,true); assert(System.resets==1);
    boot(m,99);
    assert(Particle.reboot("reboot:1")==-1);
    assert(strstr(Particle.diag,"\"lastRecoveryReason\":\"remote\""));
    assert(strstr(Particle.diag,"\"incidentReboots\":1"));
    boot(m,RESET_REASON_WATCHDOG);
    run(m,1199,false);
    assert(Particle.reboot("reboot:3")==1);
    run(m,1,false); assert(System.resets==1);
    run(m,1,false); assert(System.resets==2);
    boot(m,99);
    assert(strstr(Particle.diag,"\"incidentReboots\":3"));
    assert(!particle::Watchdog.armed && Particle.reboot("reboot:4")==-3);
    boot(m,RESET_REASON_POWER_DOWN);
    run(m,1200,false); assert(System.resets==2 && Particle.reboot("reboot:5")==-3);
    run(m,1860,true); assert(particle::Watchdog.armed);
    assert(Particle.reboot("reboot:5")==1);
    EEPROM.block=true;
    run(m,4,true); assert(System.resets==2 && Particle.reboot("reboot:5")==-2);
    puts("PASS: remote requests, duplicates, OTA cancellation, shared cap, rearm and storage failure");
    puts("PASS: simulated Device OS, ACK timeout, mixed lockout, healthy rearm, sensors, OTA and corruption");
}
