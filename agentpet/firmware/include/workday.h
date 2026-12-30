#pragma once
#include <stdint.h>
#include <string.h>

// Times are local minutes since midnight. Monday is bit 0. No fictitious
// activity is inferred from a timer, a reminder, a meeting or the IMU.
class Workday {
 public:
  enum Phase : uint8_t { Unsynced, OffDay, Before, Working, Lunch, After, Meeting, Extra, Stopped, Ready };
  struct Plan {
    uint16_t start=600, finish=1140, pause=720, resume=810;
    uint16_t interval[2]={45,90};
    uint8_t days=31, lunch=1, goal=8, sound=0, manual=1, reserved=0;
    bool valid() const {
      return manual<=1 && (manual || (start>=450 && start<finish && finish<=1410)) && days<128 && goal<=20 &&
        lunch<=1 && sound<=1 && pause<1440 && resume<1440 &&
        (manual || !lunch || (start<pause && pause<resume && resume<finish)) &&
        validInterval(interval[0]) && validInterval(interval[1]);
    }
    static bool validInterval(unsigned m) {return !m || (m>=15 && m<=180 && m%5==0);}
  };
  struct Day {
    uint32_t date=0;
    uint16_t count[2]={}, next[2]={}, meeting=0, extra=0, session=0;
    uint8_t stopped=0, reserved=0;
  };
  struct Record {
    uint32_t format=0x41505702;
    Plan plan;
    Day day;
  };
  // v1 used a 16-byte plan. Keep real counts when switching the existing
  // installation to manual, but never carry an automatic shift into manual.
  struct Previous { uint32_t format; uint8_t plan[16]; Day day; };
  bool upgrade(const Previous& old) {
    if (old.format!=0x41505701 || old.day.count[0]>999 || old.day.count[1]>999) return false;
    data_=Record{};
    data_.day.date=old.day.date;
    for(int i=0;i<2;i++) data_.day.count[i]=old.day.count[i];
    dirty_=true;
    return true;
  }
  bool restore(const Record& record) {
    const Day& d=record.day;
    if (record.format!=Record{}.format || !record.plan.valid() || d.extra>1440 ||
        d.meeting>1440 || d.stopped>1 || d.next[0]>1620 || d.next[1]>1620) return false;
    data_=record;
    minute_=-1;
    weekday_=7;
    dirty_=false;
    return true;
  }
  const Record& record() const { return data_; }
  const Plan& plan() const { return data_.plan; }
  bool dirty() const {return dirty_;}
  void saved() {dirty_=false;}
  int minute() const {return minute_;}
  uint16_t count(int i) const {return synced()?data_.day.count[i]:0;}
  uint16_t next(int i) const {return data_.day.next[i];}
  uint16_t meetingUntil() const {return data_.day.meeting;}
  bool synced() const {return minute_>=0;}
  bool selected() const {return weekday_<7 && (plan().days & (1u<<weekday_));}
  int close() const {
    if(plan().manual) return data_.day.extra;
    int regular=selected()?plan().finish:0;
    return data_.day.extra>regular?data_.day.extra:regular;
  }
  Phase phase() const {
    if(!synced()) return Unsynced;
    if(data_.day.stopped) return Stopped;
    if(plan().manual) return !session()?Ready:data_.day.meeting?Meeting:Working;
    if(!session()) return !selected()?OffDay : minute_<plan().start?Before :
      minute_>=close()?After:Lunch;
    if(data_.day.meeting>minute_) return Meeting;
    return !selected() || minute_>=plan().finish ? Extra : Working;
  }
  bool active() const {return phase()==Working || phase()==Extra;}
  int boundary() const {
    if(!plan().manual && selected() && plan().lunch && minute_<plan().pause) return plan().pause;
    return close();
  }
  bool reached(int i) const {return !i && plan().goal && count(0)>=plan().goal;}
  bool due(int i) const {
    return active() && plan().interval[i] && !reached(i) && next(i) && minute_>=next(i);
  }
  int dueKind() const {
    if(due(0) && due(1)) return next(1)<next(0)?1:0;
    return due(0)?0:due(1)?1:-1;
  }
  // A repeated Bridge heartbeat never restarts either clock. A cold start in
  // the middle of the day does not invent a morning's worth of reminders.
  void sync(uint32_t date, int weekday, int minute) {
    if(date<20200101 || weekday<0 || weekday>6 || minute<0 || minute>=1440) return;
    Day& d=data_.day;
    if (date==d.date && weekday==weekday_ && minute==minute_) return;
    const bool newDay=d.date!=date;
    const int old=minute_;
    if(newDay) { d=Day{}; d.date=date; dirty_=true; }
    minute_=minute;
    weekday_=weekday;
    if(d.meeting && minute>=d.meeting) { d.meeting=0; dirty_=true; }
    const int slot=session();
    if (slot!=d.session || (slot && !newDay && old>=0 && minute+2<old)) {
      const bool crossing=!plan().manual && slot && !newDay && old>=0 && old<slot && minute>=slot;
      begin(crossing?slot:minute);
    }
  }
  bool configure(const Plan& p) {
    if(!p.valid()) return false;
    const Plan old=plan();
    if(!memcmp(&old,&p,sizeof(Plan))) return true;
    const bool clockChange=p.manual!=old.manual || p.start!=old.start || p.finish!=old.finish || p.days!=old.days ||
        p.lunch!=old.lunch || p.pause!=old.pause || p.resume!=old.resume;
    data_.plan=p;
    Day& d=data_.day;
    if(clockChange) {
      d.meeting=d.extra=d.stopped=0;
      begin(minute_);
    } else if(synced()) {
      for(int i=0;i<2;i++) if(old.interval[i]!=p.interval[i])
        d.next[i]=session() && p.interval[i]?minute_+p.interval[i]:0;
    }
    dirty_=true;
    return true;
  }
  void complete(int i) {
    if(!synced() || i<0 || i>1) return;
    Day& d=data_.day;
    if(d.count[i]<999) ++d.count[i];
    if(session() && plan().interval[i]) d.next[i]=minute_+plan().interval[i];
    dirty_=true;
  }
  void snooze(int i) {
    if(i<0 || i>1 || !due(i)) return;
    data_.day.next[i]=minute_+10;
    dirty_=true;
  }
  bool start() {
    if(!plan().manual || !synced() || active() || phase()==Meeting) return false;
    data_.day.extra=1440;
    data_.day.stopped=0;
    data_.day.meeting=0;
    begin(minute_);
    return true;
  }
  void toggleMeeting() {
    Day& d=data_.day;
    if(plan().manual) {
      if(phase()==Meeting) {d.meeting=0;begin(minute_);}
      else if(active()) {d.meeting=1440;dirty_=true;}
      return;
    }
    if(phase()==Meeting) d.meeting=0;
    else if(active()) d.meeting=minute_+30<boundary()?minute_+30:boundary();
    else return;
    dirty_=true;
  }
  bool extend() {
    if(plan().manual || !synced() || minute_<450 || minute_>=1410 || phase()==Lunch || phase()==Before) return false;
    Day& d=data_.day;
    const bool resume=d.stopped;
    d.stopped=0;
    const bool starting=!session();
    if(!resume || starting) {
      int end=close()>minute_?close():minute_;
      d.extra=end+60<1410?end+60:1410;
    }
    if(starting || resume) begin(minute_);
    dirty_=true;
    return true;
  }
  void endToday() {
    if(!synced()) return;
    data_.day.stopped=1;
    data_.day.meeting=data_.day.extra=0;
    begin(minute_);
  }
 private:
  Record data_;
  int minute_=-1, weekday_=7;
  bool dirty_=false;
  int session() const {
    if(plan().manual) return synced() && !data_.day.stopped && data_.day.extra==1440?1:0;
    if(!synced() || data_.day.stopped || minute_<450 || minute_>=close()) return 0;
    if(!selected()) return data_.day.extra>minute_ ? 1 : 0;
    if(minute_<plan().start) return 0;
    if(!plan().lunch || minute_<plan().pause) return plan().start;
    return minute_>=plan().resume?plan().resume:0;
  }
  void begin(int from) {
    Day& d=data_.day;
    d.session=session();
    for(int i=0;i<2;i++)
      d.next[i]=(d.session && plan().interval[i])?from+plan().interval[i]:0;
    dirty_=true;
  }
};

