#!/usr/bin/env python3
"""Exercise the current sensor worker with a simulated bus. No hardware, firmware build or serial I/O."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

source = (Path(__file__).resolve().parents[1]/"src/sensor_bus.h").read_text()
types = source[source.index("enum Mode"):source.index("struct Battery")]
start = source.index("static std::atomic<uint32_t> tiltFaults")
reader = source[start:source.index("inline bool readTouch", start)]
if "MotionReader" not in reader:
    raise SystemExit("MotionReader has not been added to this firmware yet")

stubs = r"""
#include <atomic>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
using std::min;
using std::max;
using esp_err_t = int;
constexpr int ESP_OK=0, ESP_FAIL=-1, ESP_ERR_TIMEOUT=0x107;
constexpr int I2C_SDA_PIN=8, I2C_SCL_PIN=7, I2C_ADDR_QMI8658=0x6b, LOW=0, HIGH=1;

namespace SensorBus {
@TYPES@
constexpr int port=0, budget=12, tilts=1;
static std::atomic<uint32_t> faults{0}, peak{0}, dropped{0}, restarts{0}, lastError{0};
static std::atomic<Mode> requested{Off};
static uint64_t clockMs=0, enabledAt=0;
static uint8_t regs[256]={};
static uint32_t who=0, failures=0, frames=0, writes=0, timestamps=0, torn=0;
static bool online=true, badId=false, hung=false, zeroData=false, failOnce=false;
static bool slowOnce=false, tearOnce=false, inData=false, frozen=false;
static bool dataFailed=false, badConfig=false, swapMidRead=false;
static uint64_t lastData=0;
static Mode active=Off;
static int16_t xyz[]={4096,-8192,13568};
static const char* name;
static uint32_t millis(){ return uint32_t(clockMs); }
static void require(bool pass,const char* msg){
    if(!pass){
        std::fprintf(stderr,"FAIL %s at %u ms: %s (who=%u frames=%u errors=%u bus_resets=%u)\n",
                     name,millis(),msg,who,frames,failures,unsigned(restarts.load()));
        std::exit(1);
    }
}
static int digitalRead(int pin){return (hung && pin==I2C_SDA_PIN) ? LOW:HIGH;}
static void recover(){ ++restarts; hung=false; }
static bool setImu(uint8_t index,uint8_t value){
    if(!online || hung) { ++failures; return false; }
    if(index==0x60 && value==0xb0){
        std::memset(regs,0,sizeof(regs));
        regs[0x4d]=0x80;
    }
    if(index==8 && (value&1)) enabledAt=clockMs;
    regs[index]=value;
    ++writes;
    return true;
}
static esp_err_t i2c_master_write_read_device(int bus,uint8_t addr,const uint8_t* index,
                                             size_t nw,uint8_t* dst,size_t nr,int timeout){
    require(bus==port && addr==I2C_ADDR_QMI8658 && nw==1 && nr==1 && timeout>0,
            "expected an IMU single-byte combined I2C transaction");
    const uint8_t r=*index;
    if(!r) ++who;
    if(!online || hung){ ++failures; return hung ? ESP_ERR_TIMEOUT:ESP_FAIL; }
    if(!r) { *dst=badId ? 0xff:5; return ESP_OK; }
    if(r==3 && badConfig){ *dst=0; badConfig=false; return ESP_OK; }
    if(r==0x2e){
        ++timestamps;
        if(tearOnce && inData){clockMs+=16; ++torn; tearOnce=false;}
        *dst=!frozen && (clockMs/16!=lastData) ? 1 : 0;
        if(!frozen) lastData=clockMs/16;
        inData=false;
    }else if(r==0x36 || r==0x38 || r==0x3a){
        require(regs[2]==0x40 && regs[3]==7 && (regs[8]&1),"sampled without configuring IMU");
        require(clockMs-enabledAt>=51,"sampled during filter warmup");
        inData=true;
        if(swapMidRead && r==0x38){
            // Cross into a newer frame after AX has been read.
            clockMs+=16-clockMs%16; xyz[0]=-xyz[0]; xyz[1]=-xyz[1];
            swapMidRead=false;
        }
        if(failOnce && r==0x38){
            failOnce=false; hung=true; ++failures; clockMs+=12;
            dataFailed=true; return ESP_ERR_TIMEOUT;
        }
        if(slowOnce && r==0x38){slowOnce=false; clockMs+=32; dataFailed=true;}
        *dst=zeroData ? 0:uint8_t(uint16_t(xyz[(r-0x36)/2])>>8);
    }else *dst=regs[r];
    return ESP_OK;
}
static int xQueueOverwrite(int q,const Tilt* t){
    require(q==tilts,"wrong queue");
    if(!t->valid) return 1;
    require(active!=Off && t->mode==active,"valid packet tagged for wrong page");
    require(!dataFailed,"failed or late packet treated as valid");
    require(!zeroData && (t->axes[0] || t->axes[1] || t->axes[2]),"zero frame accepted");
    for(unsigned k=0;k<3;k++) require(t->axes[k]==xyz[k],"signed axis mismatch");
    ++frames;
    return 1;
}
"""
tests = r"""
static MotionReader imu;
static void tick(Mode mode=Home){
    active=mode; requested=mode; dataFailed=false;
    const uint64_t begin=clockMs;
    imu.step(mode,millis());
    clockMs=max(begin+10,clockMs);
}
static void runFor(unsigned duration, Mode mode=Home){
    const auto stop=clockMs+duration;
    while(clockMs<stop) tick(mode);
}
static void expectData(unsigned limit, Mode mode=Home){
    const auto old=frames;
    const auto begin=clockMs;
    while(clockMs-begin<limit && frames==old) tick(mode);
    require(frames>old,"did not resume within deadline");
    std::printf(" +%llums",static_cast<unsigned long long>(clockMs-begin));
}
static void run(const std::string& test){
    if(test=="boot"){
        badId=true; runFor(400); badId=false;
        require(who && !writes && !frames,"unexpected activity with invalid chip ID");
        expectData(10000);
        require(who>=2,"missed startup probe was never retried");
        return;
    }
    if(test=="config"){
        badConfig=true; expectData(1000);
        require(!badConfig && who>=2,"configuration readback error did not trigger re-probe");
        return;
    }
    if(test=="wrap") clockMs=(1ULL<<32)-750;
    if(test=="split") clockMs=14; // First steady sample at 144 ms, next at 174 ms.
    expectData(600);
    const uint32_t old=frames;
    if(test=="offline"){
        online=false;
        runFor(15000);
        require(frames==old && failures>=3 && failures<100,"offline retries missing or excessive");
        online=true;
        expectData(10000);
        require(who>=2,"missing re-probe after repeated failures");
    }else if(test=="timeout" || test=="wrap"){
        if(test=="wrap"){
            while(clockMs<(1ULL<<32)-60) tick();
            require(frames>old,"polling stalled before millis rollover");
        }
        failOnce=true;
        const auto until=clockMs+200;
        while(failOnce && clockMs<until) tick();
        require(!failOnce && failures==1 && restarts>0 && !hung,"stuck SDA did not recover");
        expectData(5000);
        if(test=="wrap"){
            runFor(500);
            require(clockMs>=(1ULL<<32),"did not cross millis rollover");
            expectData(250);
        }
    }else if(test=="zero"){
        zeroData=true; runFor(3000);
        require(frames==old,"all-zero frames were published");
        zeroData=false; expectData(10000);
    }else if(test=="pages"){
        xyz[0]=-xyz[0];
        expectData(500,Toy); runFor(150,Toy);
        runFor(200,Off);
        xyz[1]=-xyz[1]; expectData(500,Home);
        for(int i=0;i<10;i++){tick(Toy);tick(Off);tick(Home);}
        expectData(500,Home);
    }else if(test=="duplicate"){
        frozen=true; runFor(60);
        require(frames==old && timestamps>2,"sample without new data accepted");
        frozen=false; expectData(1000);
    }else if(test=="split"){
        swapMidRead=true;
        expectData(1000);
        require(!swapMidRead && crossings>0,"update during read was missed");
    }else if(test=="torn"){
        tearOnce=true;
        const auto until=clockMs+250;
        while(!torn && clockMs<until) tick();
        require(torn==1 && frames==old,"split sample accepted");
        expectData(1000);
    }else if(test=="late"){
        slowOnce=true; runFor(200);
        require(!slowOnce,"late transfer never injected");
        expectData(5000);
    }else require(false,"unrecognized test");
}
} // namespace SensorBus
int main(int argc,char** argv){
    using namespace SensorBus;
    if(argc!=2) return 2;
    name=argv[1];
    std::printf("%-8s",name);
    run(name);
    std::printf(" PASS  who=%u valid=%u failures=%u resets=%u\n",who,frames,failures,unsigned(restarts.load()));
}
"""

cpp = stubs.replace("@TYPES@", types) + "\n" + reader + "\n" + tests
with tempfile.TemporaryDirectory(prefix="agentpet-check-imu-") as td:
    env = dict(os.environ, TMPDIR=td, TMP=td, TEMP=td, CLANG_MODULE_CACHE_PATH=td)
    exe = str(Path(td) / "imu-tests")
    subprocess.run([*shlex.split(os.environ.get("CXX", "c++")), "-std=c++17", "-O1",
                    "-x", "c++", "-", "-o", exe], input=cpp, text=True, check=True, env=env)
    failed = []
    for case in ("boot", "offline", "timeout", "zero", "pages", "wrap", "torn", "late",
                 "config", "duplicate", "split"):
        if subprocess.run([exe, case], timeout=5, env=env).returncode:
            failed.append(case)
    if failed:
        raise SystemExit("Failed: " + ", ".join(failed))
