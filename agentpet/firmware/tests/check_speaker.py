"""Host-only DAC and meter tests. No physical microphone, speaker, serial or network."""
import os
from pathlib import Path
import subprocess
import tempfile

STUBS = {
    "ArduinoJson.h": "#include <stddef.h>\nclass JsonDocument;\n",
    "Arduino.h": r"""
#pragma once
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
using std::min;
using std::max;
constexpr double PI = 3.141592653589793;
static uint32_t nowMs;
inline uint32_t millis(){return nowMs;}
static int16_t psram[32768];
inline void* ps_malloc(size_t size){assert(size<=sizeof(psram));return psram;}
""",
    "Wire.h": r"""
#pragma once
#include "board_pins_35b.h"
struct FakeWire {
    uint8_t regs[128][256]{}, addr{}, reg{}, val{};
    int bytes{}, enables{};
    unsigned adcReads{}, scaleWrites{};
    bool discardGain=false;
    bool badAdc{};
    FakeWire(){
        regs[I2C_ADDR_ES8311][0xfd]=0x83;
        regs[I2C_ADDR_ES8311][0xfe]=0x11;
        regs[I2C_ADDR_TCA9554][1]=0x25;
        regs[I2C_ADDR_TCA9554][3]=0xff;
    }
    bool on() const {return regs[I2C_ADDR_TCA9554][1] & (1<<TCA_PIN_PA_CTRL);}
    void beginTransmission(uint8_t a){addr=a;bytes=0;}
    void write(uint8_t x){if(!bytes++) reg=x;else val=x;}
    int endTransmission(bool stop=true){
        assert(bytes==(stop?2:1));
        if(stop){
            bool seen=on();
            if(addr==I2C_ADDR_ES8311 && reg==0x16) {
                assert(!on());
                ++scaleWrites;
                if(discardGain) return 0;
            }
            regs[addr][reg]=val;
            if(on()&&!seen) ++enables;
        }
        return 0;
    }
    int requestFrom(uint8_t a, uint8_t n){assert(a==addr && n==1); return 1;}
    uint8_t read(){
        if(addr==I2C_ADDR_ES8311 && reg==0x0a){
            ++adcReads;
            if(badAdc) return 0xff;
        }
        return regs[addr][addr==I2C_ADDR_TCA9554 && !reg?1:reg];
    }
} Wire;
""",
    "esp_heap_caps.h": r"""
constexpr unsigned MALLOC_CAP_DMA=1, MALLOC_CAP_INTERNAL=2;
static unsigned available=48000;
inline unsigned heap_caps_get_free_size(unsigned caps){
    assert(caps==(MALLOC_CAP_DMA|MALLOC_CAP_INTERNAL)); return available;
}
""",
    "driver/i2s.h": r"""
#include <Wire.h>
using esp_err_t=int;
using i2s_mode_t=int;
using i2s_port_t=int;
enum {ESP_OK=0, ESP_ERR_TIMEOUT=0x107, I2S_NUM_0=0, I2S_MODE_MASTER=1, I2S_MODE_TX=2, I2S_MODE_RX=4,
      I2S_BITS_PER_SAMPLE_16BIT=16, I2S_CHANNEL_FMT_RIGHT_LEFT=1, I2S_COMM_FORMAT_STAND_I2S=1,
      I2S_MCLK_MULTIPLE_256=256, I2S_PIN_NO_CHANGE=-1};
struct i2s_config_t{
    int mode,sample_rate,bits_per_sample,channel_format,communication_format,
        mclk_multiple,dma_buf_count,dma_buf_len,tx_desc_auto_clear;
};
struct i2s_pin_config_t {int mck_io_num,bck_io_num,ws_io_num,data_out_num,data_in_num;};
enum Failure {ok,installErr,pinErr,zeroErr,adcErr,readErr,partialErr,stalled};
static Failure failAt;
static unsigned installs, uninstalls, pinsSet, cleared, samples, nonzero;
static bool active, receiving;
static unsigned rxInstalls, rxStops, rxFrames, rxAt;
static int liveChannel=-1, quietPeak=0;
static int expectedRate;
int i2s_driver_install(int port,const i2s_config_t* cfg,int,void*){
    assert(!active && !Wire.on() && port==I2S_NUM_0);
    const bool rx = cfg->mode==(I2S_MODE_MASTER|I2S_MODE_RX);
    assert(rx || cfg->mode==(I2S_MODE_MASTER|I2S_MODE_TX));
    assert(cfg->sample_rate==(rx?16000:expectedRate));
    assert(cfg->bits_per_sample==I2S_BITS_PER_SAMPLE_16BIT);
    assert(cfg->channel_format==I2S_CHANNEL_FMT_RIGHT_LEFT);
    assert(cfg->communication_format==I2S_COMM_FORMAT_STAND_I2S);
    assert(cfg->mclk_multiple==I2S_MCLK_MULTIPLE_256);
    ++installs;
    if(failAt==installErr) return 0x101;
    active=true;
    receiving=rx;
    if(rx){++rxInstalls;rxAt=millis();}
    return ESP_OK;
}
int i2s_set_pin(int,const i2s_pin_config_t* pins){
    assert(active && !Wire.on());
    assert(pins->mck_io_num==I2S_MCLK_PIN && pins->bck_io_num==I2S_SCLK_PIN);
    assert(pins->ws_io_num==I2S_LRCK_PIN);
    assert(pins->data_out_num==(receiving?I2S_PIN_NO_CHANGE:I2S_DSDIN_PIN));
    assert(pins->data_in_num==(receiving?I2S_ASDOUT_PIN:I2S_PIN_NO_CHANGE));
    ++pinsSet;
    return failAt==pinErr?0x102:ESP_OK;
}
int i2s_zero_dma_buffer(int){
    assert(active && !Wire.on());
    ++cleared;
    return failAt==zeroErr?0x103:ESP_OK;
}
int i2s_read(int port,void* buf,size_t size,size_t* count,int wait){
    assert(active && receiving && !Wire.on() && port==I2S_NUM_0);
    assert(wait==0 && size==1024 && buf && count);
    assert(Wire.adcReads && Wire.regs[I2C_ADDR_ES8311][0x0A]==0x0C);
    assert(Wire.regs[I2C_ADDR_ES8311][0x0E]==0x02);
    *count=0;
    if(failAt==readErr) return 0x104;
    if(failAt==partialErr){*count=3;return ESP_OK;}
    if(failAt==stalled) return ESP_ERR_TIMEOUT;
    if(millis()-rxAt<16) return ESP_ERR_TIMEOUT;
    rxAt=millis();
    auto* pcm=static_cast<int16_t*>(buf);
    memset(pcm,0,size);
    // Exactly two cycles per transfer. Test the two mono placements separately.
    // For quietPeak only, approximate a 6 dB input-scale change by 2x.
    const int steps=Wire.regs[I2C_ADDR_ES8311][0x16]&7;
    assert(steps>=2 && steps<=4);
    const int peak=quietPeak ? quietPeak*(1<<(steps-1)) : 10000;
    if(liveChannel>=0)for(int i=0;i<256;i++)
        pcm[i*2+liveChannel]=int16_t(peak*std::sin(2*PI*125*i/16000));
    *count=size;
    ++rxFrames;
    return ESP_OK;
}
int i2s_write(int,const void* buf,size_t size,size_t* count,int){
    assert(active && !receiving && Wire.on() && failAt==ok && size%4==0);
    auto data=static_cast<const int16_t*>(buf);
    for(size_t i=0;i<size/4;i++){
        assert(data[2*i]==data[2*i+1]);
        nonzero+=(data[2*i]!=0);
    }
    samples+=size/4;
    *count=size;
    return ESP_OK;
}
int i2s_driver_uninstall(int){
    assert(active && !Wire.on());
    ++uninstalls;
    if(receiving) ++rxStops;
    active=receiving=false;
    return ESP_OK;
}
""",
    "mbedtls/base64.h": r"""
// Substitute one deterministic decoded PCM block. Not a test of the Base64 library.
int mbedtls_base64_decode(unsigned char* out,size_t len,size_t* used,const unsigned char*,size_t n){
    assert(n==2732 && len==2048);
    for(unsigned i=0;i<len/2;i++){
        const int16_t sample=int16_t(10000*std::sin(2*PI*125*i/32000));
        memcpy(out+2*i,&sample,sizeof(sample));
    }
    *used=len;
    return 0;
}
""",
}

CHECK = r"""
#include "speaker.cpp"
static std::string event;
void Radio::reply(const char* fmt,...){
    char buf[512];
    va_list ap;
    va_start(ap,fmt);
    int n=vsnprintf(buf,sizeof(buf),fmt,ap);
    va_end(ap);
    assert(n>0 && n<int(sizeof(buf)));
    event=buf;
}

void attempt(bool pcm,Failure failure,const char* result,int error){
    assert(!Speaker::playing() && !Speaker::streaming() && !active && !Wire.on());
    unsigned before=Speaker::diagnostics().attempts;
    available-=97; // distinguish a fresh snapshot from a stale value
    event.clear();
    failAt=failure;
    expectedRate=pcm?32000:16000;
    installs=uninstalls=pinsSet=cleared=samples=nonzero=Wire.enables=0;
    if(pcm) Speaker::musicPacket(53,0,std::string(2732,'A').c_str(),true);
    else Speaker::test(false,50);
    assert(Speaker::playing()==(failure==ok));
    assert(Speaker::streaming()==(pcm && failure==ok));
    for(int i=0;i<300 && Speaker::playing();i++){
        nowMs+=10;
        Speaker::poll(false,50);
    }
    assert(!Speaker::playing() && !Speaker::streaming() && !active && !Wire.on());
    assert(Wire.regs[I2C_ADDR_TCA9554][1]==0x25 && Wire.regs[I2C_ADDR_TCA9554][3]==0x7f);
    assert(installs==1 && pinsSet==(failure!=installErr));
    assert(cleared==(failure==zeroErr || failure==ok));
    assert(uninstalls==(failure!=installErr) && Wire.enables==(failure==ok));
    const auto& d=Speaker::diagnostics();
    unsigned count=failure==ok?(pcm?1024u:6400u):0u;
    assert(d.attempts==before+1 && d.dmaFree==available && d.driverError==error);
    assert(d.paOff && d.frames==count && samples==count && (nonzero>0)==(failure==ok));
    assert(!strcmp(d.result,result));
    assert(event.find(pcm?"\"evt\":\"music_done\"":"\"evt\":\"speaker_test\"")!=std::string::npos);
    assert(event.find(std::string("\"result\":\"")+result+"\"")!=std::string::npos);
    assert(event.find("\"frames\":"+std::to_string(count)+",")!=std::string::npos);
    assert(event.find("\"pa_off\":true")!=std::string::npos);
    printf("PASS %s #%u %s frames=%u driver=%d pa_off=true\n",
        pcm?"PCM":"Test",d.attempts,result,count,error);
}
enum Source { Off=0, Warming=1, Microphone=2, Playback=3, Paused=4, Error=5 };

void advance(unsigned ms=1,unsigned sensitivity=1){
    for(unsigned i=0;i<ms;++i){
        ++nowMs;
        Speaker::poll(false,50);
        Speaker::pollMeter(true,sensitivity);
        if(receiving) assert(active && !Wire.on() && !Speaker::playing());
    }
}

void stopMeter(){
    Speaker::pollMeter(false);
    assert(!active && !receiving && !Wire.on() && rxInstalls==rxStops);
    assert(Speaker::meterSource()==Off && !Speaker::meterLevel());
    assert(Speaker::meterGainDB()==0);
}

void startMeter(){
    assert(!Speaker::playing() && !active && !Wire.on());
    liveChannel=-1;
    Wire.adcReads=0;
    const unsigned before=rxFrames;
    const int powerUps=Wire.enables;
    bool warming=false;
    for(int i=0;i<3000 && rxFrames==before;++i){
        advance();
        warming |= Speaker::meterSource()==Warming;
    }
    assert(warming && active && receiving && rxFrames>before);
    assert(Wire.enables==powerUps && Wire.adcReads>0);
    advance(160);
    assert(Speaker::meterSource()==Microphone && Speaker::meterLevel()==0);
}

void adjustGain(){
    Wire.regs[I2C_ADDR_ES8311][0x16]=0x21;
    const auto first=Wire.scaleWrites;
    startMeter();
    assert(Speaker::meterGainDB()==18 && Wire.scaleWrites==first+1);
    assert(Wire.regs[I2C_ADDR_ES8311][0x16]==0x23);
    const unsigned installsBefore=rxInstalls;
    quietPeak=36;
    liveChannel=1;
    for(unsigned s: {0u,1u,2u}){
        advance(1,s);
        assert(Speaker::meterSource()==Warming && !Speaker::meterLevel());
        assert(Speaker::meterGainDB()==12+6*s);
        assert(Wire.regs[I2C_ADDR_ES8311][0x16]==0x22+s);
        advance(112,s);
        assert(!Speaker::meterLevel());
        advance(450,s);
        assert(Speaker::meterSource()==Microphone);
        assert((s==0) == (Speaker::meterLevel()==0));
        assert(Wire.scaleWrites==first+2+s && rxInstalls==installsBefore);
        printf("PASS mic gain readback +%u dB, simulated quiet input level %u, no driver restart\n",
            unsigned(Speaker::meterGainDB()),unsigned(Speaker::meterLevel()));
    }
    quietPeak=0;
    liveChannel=-1;
    advance(480,2);
    assert(!Speaker::meterLevel());
    Wire.discardGain=true;
    advance(2,1);
    assert(Speaker::meterSource()==Error && !active && !Speaker::meterGainDB());
    Wire.discardGain=false;
    stopMeter();
    puts("PASS failed gain readback releases microphone");
}
void mono(int channel){
    const unsigned attempts=Speaker::diagnostics().attempts;
    const int powerUps=Wire.enables;
    event.clear();
    startMeter();
    const unsigned before=rxFrames;
    liveChannel=channel;
    advance(512);
    const unsigned value=Speaker::meterLevel(), band=Speaker::meterBand();
    assert(Speaker::meterSource()==Microphone && value>0 && value<=5 && band==0 && rxFrames>before);
    liveChannel=-1;
    advance(1000);
    assert(!Speaker::meterLevel() && Speaker::meterSource()==Microphone);
    stopMeter();
    assert(Wire.enables==powerUps && attempts==Speaker::diagnostics().attempts);
    assert(event.empty());
    printf("PASS 125 Hz channel %d: level=%u band=%u, fades in silence, PA kept off\n",
           channel,value,band);
}

void failure(Failure problem){
    assert(!active && !Wire.on());
    const int powerUps=Wire.enables;
    Wire.badAdc=problem==adcErr;
    failAt=problem;
    if(problem==readErr || problem==partialErr || problem==stalled){
        failAt=ok;
        startMeter();
        failAt=problem;
    }
    for(int i=0;i<3000 && Speaker::meterSource()!=Error;i++)advance();
    assert(Speaker::meterSource()==Error && !active && !Wire.on() && !receiving);
    assert(powerUps==Wire.enables && rxInstalls==rxStops);
    failAt=ok;
    Wire.badAdc=false;
    if(problem==stalled){
        const unsigned installsAtError=installs;
        advance(2999);
        assert(Speaker::meterSource()==Error && !active && installs==installsAtError);
        advance(1300);
        assert(receiving && Speaker::meterSource()==Microphone && installs==installsAtError+1);
    } else {
        stopMeter();
        startMeter();
    }
    stopMeter();
    printf("PASS RX failure %d released hardware and restarted\n",int(problem));
}

void takeover(bool pcm,bool notice){
    startMeter();
    liveChannel=0;
    advance(160);
    assert(Speaker::meterLevel()>0);
    const unsigned before=rxFrames, attempts=Speaker::diagnostics().attempts;
    const int powerUps=Wire.enables;
    expectedRate=pcm?32000:16000;
    samples=nonzero=0;
    if(pcm){
        // Supply enough 32 kHz audio to cross analysis windows in pump().
        for(unsigned n=0;n<4;++n)
            Speaker::musicPacket(78,n,std::string(2732,'A').c_str(),n==3);
    }
    else if(notice)assert(Speaker::notify(1,50));
    else Speaker::test(false,50);
    assert(active && !receiving && Speaker::playing() && rxInstalls==rxStops);
    advance();
    assert(Speaker::meterSource()==(pcm?Playback:Paused));
    bool internalLevel=false;
    for(int i=0;i<3000 && Speaker::playing();++i){
        assert(!receiving && rxFrames==before);
        if(pcm && samples && Speaker::meterLevel())internalLevel=true;
        advance();
    }
    assert(!Speaker::playing() && !Speaker::streaming() && !Wire.on());
    assert(samples==(pcm?4096u:6400u) && nonzero && Wire.enables==powerUps+1);
    if(pcm)assert(internalLevel);
    const auto& d=Speaker::diagnostics();
    assert(d.attempts==attempts+1 && d.paOff && !strcmp(d.result,"tx_complete"));
    for(int i=0;i<3000 && !(Speaker::meterSource()==Microphone && Speaker::meterLevel());++i)
        advance();
    assert(rxFrames>before && receiving && Speaker::meterSource()==Microphone);
    assert(Speaker::meterLevel()>0 && !Wire.on() && Wire.enables==powerUps+1);
    stopMeter();
    printf("PASS RX -> %s TX -> RX arbitration and PA shutdown\n",
           pcm?"PCM":notice?"Notice":"Test");
}

int main(){
    assert(!strcmp(Speaker::diagnostics().result,"idle"));
    Speaker::test(true,50);
    assert(event.find("muted")!=std::string::npos && !installs && !Wire.on());
    assert(Speaker::diagnostics().attempts==0);
    for(bool pcm:{false,true}){
        attempt(pcm,installErr,"i2s_install",0x101);
        attempt(pcm,ok,"tx_complete",0);
        attempt(pcm,pinErr,"i2s_pin",0x102);
        attempt(pcm,ok,"tx_complete",0);
        attempt(pcm,zeroErr,"i2s_zero",0x103);
        attempt(pcm,ok,"tx_complete",0);
    }
    puts("PASS muted guard and 12 attempts (6 failures, 6 immediate retries). Host stubs only.");
    stopMeter();
    const int powerUps=Wire.enables;
    for(int i=0;i<1000 && !receiving;++i)advance();
    assert(receiving && Speaker::meterSource()==Warming);
    stopMeter();
    assert(!rxFrames && Wire.enables==powerUps);
    puts("PASS immediate cancellation during ADC warm-up");
    adjustGain();
    for(int channel:{0,1})mono(channel);
    for(Failure problem:{installErr,pinErr,adcErr,readErr,partialErr,stalled})failure(problem);
    takeover(false,false);
    takeover(false,true);
    takeover(true,false);
    puts("PASS meter: opt-out, both mono slots, RX failures, playback priority, restart");
}
"""

if __name__ == "__main__":
    fw = Path(__file__).resolve().parents[1]
    with tempfile.TemporaryDirectory(prefix="speaker-host-") as td:
        root = Path(td)
        for name, body in {**STUBS, "check.cpp": CHECK}.items():
            f = root / name
            f.parent.mkdir(parents=True, exist_ok=True)
            f.write_text(body, encoding="utf-8")
        env = dict(os.environ, TMPDIR=td, CLANG_MODULE_CACHE_PATH=str(root / "modules"),
                   UBSAN_OPTIONS="halt_on_error=1")
        subprocess.run(["clang++", "-std=c++17", "-O1", "-fsanitize=address,undefined",
                        "-I.", "-I", str(fw / "src"), "-I", str(fw / "include"),
                        "check.cpp", "-o", "check"], cwd=root, check=True, env=env)
        subprocess.run([str(root / "check")], cwd=root, check=True, env=env)
