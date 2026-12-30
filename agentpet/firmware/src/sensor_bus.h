#pragma once
#include <atomic>
#include <initializer_list>
#include <driver/i2c.h>
#include <soc/i2c_struct.h>
#include "board_pins_35b.h"
#include "board_i2c.h"

// Only this task polls the sensors. LVGL owns all gesture state. The audio
// codec still uses Wire, so use IDF transactions with private buffers on the
// same driver rather than sharing Wire's RX buffer across tasks.
namespace SensorBus {
constexpr i2c_port_t port=I2C_NUM_0;
constexpr TickType_t budget=pdMS_TO_TICKS(12);
constexpr uint32_t frequency=100000;
// A full tile paint plus a synchronous LCD transfer can exceed 100 ms.
constexpr unsigned capacity=24;
enum Mode {Off,Home,Toy};
struct Packet {
  uint32_t at;
  uint8_t raw[14];
  bool ok;
};
struct Tilt {
  uint32_t at;
  int16_t axes[3];
  Mode mode;
  bool valid;
};
struct Battery {int level;bool charging;};
static QueueHandle_t touches=nullptr,tilts=nullptr,power=nullptr;
static std::atomic<Mode> requested{Off};
// J8 5V is USB VBUS. A battery can keep the S3 running without powering
// the strip. A failed or stale status sample must not authorize RMT output.
static std::atomic<uint32_t> lastVbus{0};
inline bool stripPowered(uint32_t now) {
  const uint32_t at=lastVbus.load();
  return at && uint32_t(now-at)<=60;
}
static std::atomic<uint32_t> faults{0},peak{0},dropped{0},restarts{0},lastError{0};

inline void setDeadline(){
  // Arduino sets the clock stretch limit to 31. On S3 it is an exponent.
  // Re-enable after a peripheral reset as well (2^18 ticks at 40 MHz).
  i2c_set_timeout(port,18);
  I2C0.to.time_out_en=1;
  I2C0.ctr.conf_upgate=1;
}
inline void checkBus(){
  if(!I2C0.to.time_out_en || I2C0.to.time_out_value!=18){
    std::lock_guard<std::mutex> lock(boardWireMutex());
    setDeadline();
  }
}
inline bool startBus(){
  if(!Wire.begin(I2C_SDA_PIN,I2C_SCL_PIN,frequency)) return false;
  Wire.setTimeOut(12);
  setDeadline();
  return true;
}
inline void recover(){
  std::lock_guard<std::mutex> lock(boardWireMutex());
  ++restarts;
  Wire.end();
  // Clear a stuck target with up to nine clocks and a STOP. Only drive low.
  constexpr int sda=I2C_SDA_PIN,scl=I2C_SCL_PIN;
  pinMode(sda,INPUT_PULLUP);
  pinMode(scl,INPUT_PULLUP);
  delayMicroseconds(10);
  if(!digitalRead(sda) && digitalRead(scl)){
    digitalWrite(scl,HIGH);
    pinMode(scl,OUTPUT_OPEN_DRAIN | PULLUP);
    for(int i=0;i<9 && !digitalRead(sda);i++){
      digitalWrite(scl,LOW);delayMicroseconds(6);
      digitalWrite(scl,HIGH);delayMicroseconds(6);
    }
    digitalWrite(scl,LOW);
    digitalWrite(sda,LOW);
    pinMode(sda,OUTPUT_OPEN_DRAIN | PULLUP);
    delayMicroseconds(6);
    digitalWrite(scl,HIGH);delayMicroseconds(6);
    digitalWrite(sda,HIGH);delayMicroseconds(6);
  }
  startBus();
}
inline bool reg(uint8_t addr,uint8_t index,uint8_t* bytes,size_t count=1){
  return i2c_master_write_read_device(port,addr,&index,1,bytes,count,budget)==ESP_OK;
}
inline bool setImu(uint8_t index,uint8_t value){
  const uint8_t bytes[]={index,value};
  return i2c_master_write_to_device(port,I2C_ADDR_QMI8658,bytes,2,budget)==ESP_OK;
}
static std::atomic<uint32_t> tiltFaults{0},tiltPeak{0},tiltReads{0};
static std::atomic<uint32_t> rejected{0},resyncs{0},sampleGap{0},crossings{0},badRegister{0};
static std::atomic<bool> present{false};

// All waits are deadlines, never delays in the touch worker. A transport
// error invalidates the entire sample, including axes already received.
struct MotionReader {
  enum Phase {Probe,Resetting,Warming,Reading};
  Phase phase=Probe;
  Mode active=Off;
  unsigned errors=0;
  uint32_t since=0,wait=0,previous=0;
  bool hasPrevious=false;
  uint8_t failedReg=0;
  bool read(uint8_t index,uint8_t& value){
    failedReg=index;
    return i2c_master_write_read_device(port,I2C_ADDR_QMI8658,&index,1,&value,1,budget)==ESP_OK;
  }
  bool write(uint8_t index,uint8_t value){
    failedReg=index;
    return setImu(index,value);
  }
  void schedule(Phase state,uint32_t ms){
    phase=state;
    since=millis();
    wait=ms;
  }
  void failed(bool io){
    if(io){
      ++tiltFaults;
      ++faults;
      badRegister=failedReg;
      if(!digitalRead(I2C_SDA_PIN) || !digitalRead(I2C_SCL_PIN)) recover();
    }else ++rejected;
    Tilt invalid{};
    invalid.at=millis();
    invalid.mode=active;
    xQueueOverwrite(tilts,&invalid);
    if(phase==Reading && ++errors<3){
      // Retry transport failures at the next tick. If data was stale,
      // give the accelerometer one sample period to produce new data.
      schedule(Reading,io?0U:17U);
      return;
    }
    if(phase!=Probe) ++resyncs;
    present=false;
    errors=0;
    schedule(Probe,phase==Probe?200U:0U);
  }
  void sample(){
    const uint32_t start=millis();
    // STATUS0.aDA reports a new accelerometer sample since the last read.
    // Reading TIMESTAMP_LOW here is itself a periodic source of timeouts.
    uint8_t status=0;
    if(!read(0x2e,status)) return failed(true);
    if(!(status&1)) return failed(false);
    // A six-byte burst can leave SDA low on this board. These three signed
    // MSBs give 1/64 g per step at +/-2 g. Read each with its own STOP.
    // Recheck aDA after Z. If new data arrived, reread all three axes.
    Tilt t{};
    t.mode=active;
    for(unsigned pass=0;pass<2;pass++){
      for(unsigned axis=0;axis<3;axis++){
        uint8_t high=0;
        if(!read(0x36+2*axis,high)) return failed(true);
        t.axes[axis]=(int(high)-(high>=128?256:0))*256;
      }
      if(!read(0x2e,status)) return failed(true);
      if(!(status&1)) break;
      ++crossings;
      if(pass) return failed(false);
    }
    t.at=millis();
    if(t.at-start>10 ||
       !(t.axes[0] || t.axes[1] || t.axes[2])) return failed(false);
    if(hasPrevious && t.at-previous>sampleGap.load()) sampleGap=t.at-previous;
    previous=t.at;
    hasPrevious=true;
    errors=0;
    t.valid=true;
    ++tiltReads;
    xQueueOverwrite(tilts,&t);
    schedule(Reading,25);
  }
  void step(Mode mode,uint32_t now){
    if(mode!=active){
      active=mode;
      hasPrevious=false;
      errors=0;
      if(mode==Off){
        if(phase==Warming || phase==Reading){
          if(!write(0x08,0)) failed(true);
        }
        schedule(Probe,0);
        return;
      }
    }
    if(mode==Off || now-since<wait) return;
    const uint32_t start=millis();
    advance();
    const uint32_t elapsed=millis()-start;
    if(elapsed>tiltPeak.load()) tiltPeak=elapsed;
  }
  void advance(){
    uint8_t v=0;
    switch(phase){
      case Probe:
        if(!read(0,v)) return failed(true);
        if(v!=5) return failed(false);
        present=true;
        if(!write(0x60,0xb0)) return failed(true);
        schedule(Resetting,45);
        break;
      case Resetting:
        if(!write(2,0x40) || !write(3,7) || !write(8,1)) return failed(true);
        schedule(Warming,65);
        break;
      case Warming:
        for(uint8_t index:{2,3,8}){
          if(!read(index,v)) return failed(true);
          if(v!=(index==2?0x40:index==3?7:1)) return failed(false);
        }
        schedule(Reading,0);
        break;
      case Reading:
        sample();
        break;
    }
  }
};
inline bool readTouch(Packet& p){
  // AXS15231B requires a STOP between the command and its 14-byte report.
  static const uint8_t cmd[]={0xb5,0xab,0xa5,0x5a,0,0,0,14,0,0,0};
  esp_err_t rc=i2c_master_write_to_device(port,I2C_ADDR_TOUCH,cmd,sizeof(cmd),budget);
  if(rc!=ESP_OK){lastError=unsigned(rc)&0xffff;return false;}
  rc=i2c_master_read_from_device(port,I2C_ADDR_TOUCH,p.raw,sizeof(p.raw),budget);
  if(rc!=ESP_OK) lastError=0x10000|(unsigned(rc)&0xffff);
  return rc==ESP_OK;
}
inline void run(void*){
  uint32_t lastPower=0, lastVbusPoll=0;
  MotionReader motion;
  unsigned failed=0;
  uint32_t lastRecovery=0;
  for(;;){
    checkBus();
    const uint32_t start=millis();
    Packet p{};
    p.ok=readTouch(p);
    p.at=millis();
    if(p.at-start>25) p.ok=false;
    if(!p.ok){
      ++faults;
      if(++failed>=3 && p.at-lastRecovery>=250){
        recover();
        failed=0;
        lastRecovery=millis();
      }
    }else failed=0;
    if(xQueueSend(touches,&p,0)!=pdTRUE){
      Packet old;
      if(xQueueReceive(touches,&old,0)==pdTRUE) ++dropped;
      xQueueSend(touches,&p,0);
    }

    // A missing touch controller need not starve the IMU on a free bus.
    if(p.ok || (!I2C0.sr.bus_busy && digitalRead(I2C_SDA_PIN) && digitalRead(I2C_SCL_PIN)))
      motion.step(requested.load(),millis());
    if(p.ok && start-lastVbusPoll>=24){
      lastVbusPoll=start;
      uint8_t status=0;
      bool ok=reg(I2C_ADDR_AXP2101,0,&status);
      lastVbus.store(ok && (status&0x20) ? millis() : 0);
      if(ok && start-lastPower>=5000){
        lastPower=start;
        Battery b{-1,false};
        if(status&8){
          uint8_t charge=0,percent=0;
          ok=reg(I2C_ADDR_AXP2101,1,&charge) && reg(I2C_ADDR_AXP2101,0xa4,&percent);
          if(ok && percent<=100) b={percent,(charge>>5)==1};
        }
        if(ok) xQueueOverwrite(power,&b);
      }
      if(!ok) ++faults;
    }
    const uint32_t elapsed=millis()-start;
    if(elapsed>peak.load()) peak=elapsed;
    // No backlog of overdue reads after a stalled transfer.
    vTaskDelay(pdMS_TO_TICKS(elapsed<10?10-elapsed:1));
  }
}
inline bool begin(){
  touches=xQueueCreate(capacity,sizeof(Packet));
  tilts=xQueueCreate(1,sizeof(Tilt));
  power=xQueueCreate(1,sizeof(Battery));
  return touches && tilts && power &&
    xTaskCreatePinnedToCore(run,"pet-sensors",3584,nullptr,2,nullptr,1)==pdPASS;
}
} // namespace SensorBus
