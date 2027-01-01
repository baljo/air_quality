#pragma once
#include <stdint.h>
#include <stdio.h>
#include <assert.h>
#include <string.h>
enum { RESET_REASON_PIN_RESET, RESET_REASON_POWER_DOWN, RESET_REASON_POWER_BROWNOUT, RESET_REASON_UPDATE, RESET_REASON_WATCHDOG, RESET_NO_WAIT, PRIVATE, WITH_ACK, SYSTEM_UPDATE_STATUS_IN_PROGRESS };
struct Clock { uint64_t ms=0; int cause=RESET_REASON_POWER_DOWN, resets=0, ota=0;
 uint64_t millis(){return ms;} int resetReason(){return cause;} int updateStatus(){return ota;}
 void reset(int){ ++resets; } int freeMemory(){return 2000000;}
} System;
struct Date { bool isValid(){return true;} uint32_t now(){return 1800000000+System.ms/1000;} } Time;
struct Store { unsigned char data[2048]; bool block=false;
 Store(){memset(data,255,sizeof(data));} unsigned length(){return sizeof(data);}
 template<class T> void get(int a,T& v){ memcpy(&v,data+a,sizeof(v)); }
 template<class T> void put(int a,const T& v){ if(!block)memcpy(data+a,&v,sizeof(v)); }
} EEPROM;
struct Logger { void error(const char*,...){} void warn(const char*,...){} void info(const char*,...){} } Log;
namespace particle {
enum class WatchdogCap {RESET};
struct WatchdogConfiguration {WatchdogConfiguration& timeout(int v){assert(v==120000);return *this;} void capabilities(WatchdogCap){} };
struct W {bool armed=false;int init(WatchdogConfiguration&){return 0;}int start(){armed=true;return 0;} int refresh(){assert(armed);return 0;} } Watchdog;
template<class T> struct Future {bool ready=true, ok=true;bool isDone(){return ready;}bool isSucceeded(){assert(ready);return ok;}bool result(){assert(ready);return ok;}};
}
struct Radio {bool online=true;bool ready(){return online;} void connect(){} struct Signal {operator int()const{return -65;} float getQuality(){return 77.0f;}};Signal RSSI(){return {};} } WiFi;
struct CloudDisconnectOptions {CloudDisconnectOptions& reconnect(bool){return *this;}};
#include <functional>
#include <string>
using String = std::string;
struct Cloud {
 std::function<int(String)> reboot;
 template<class T> bool function(const char* key, int (T::*fn)(String), T* obj){
    assert(!strcmp(key,"air_quality_reboot"));
    reboot=[=](String arg){return (obj->*fn)(arg);};
    return true;
 }
 bool up=true, deliver=true, hang=false;char* diag=nullptr;
 bool variable(const char*,char* d){diag=d;return true;} bool connected(){return up;}void connect(){}void disconnect(CloudDisconnectOptions&){}
 particle::Future<bool> publish(const char*,const char*,int,int){return {!hang,deliver};}
} Particle;
