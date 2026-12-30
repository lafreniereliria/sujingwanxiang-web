// Deterministic simulation. No device clock, activity counters or network touched.
#include "workday.h"
#include <cassert>
#include <cstdio>

static void manualShift() {
  puts("Manual office simulation, 45/90. Times after a break restart at Continue.");
  static_assert(sizeof(Workday::Previous)==40, "old saved-day layout");
  Workday::Previous old{};
  old.format=0x41505701;old.day.date=20261228;old.day.count[0]=5;old.day.count[1]=3;
  old.day.session=810;old.day.next[0]=1010;
  Workday desk;
  assert(desk.upgrade(old));
  assert(!desk.start());
  desk.sync(20261228,0,975);
  assert(desk.phase()==Workday::Ready && desk.count(0)==5 && desk.count(1)==3 && !desk.next(0));
  assert(desk.plan().manual && desk.plan().interval[0]==45 && desk.plan().interval[1]==90);
  auto jump=[&](int m){desk.sync(20261229,1,m);};
  auto log=[&](const char* step) {
    printf("%02d:%02d %-18s water %u, stand %u\n",desk.minute()/60,desk.minute()%60,step,
           unsigned(desk.count(0)),unsigned(desk.count(1)));
  };
  jump(570);assert(desk.phase()==Workday::Ready && !desk.count(0) && !desk.count(1));log("idle");
  jump(615);assert(desk.start() && !desk.start() && desk.next(0)==660 && desk.next(1)==705);log("start");
  jump(660);assert(desk.dueKind()==0);desk.snooze(0);assert(!desk.count(0) && desk.next(0)==670);log("water +10 min");
  jump(670);assert(desk.due(0));desk.complete(0);assert(desk.next(1)==705 && desk.next(0)==715);log("drink");
  jump(705);assert(desk.dueKind()==1);desk.complete(1);log("stand");
  jump(715);assert(desk.dueKind()==0);desk.complete(0);log("drink");
  jump(735);desk.toggleMeeting();log("pause");
  Workday boot;
  assert(boot.restore(desk.record()));boot.sync(20261229,1,815);
  assert(boot.phase()==Workday::Meeting && boot.dueKind()==-1 && !boot.start());
  jump(820);assert(desk.phase()==Workday::Meeting && !desk.due(0) && !desk.due(1));
  desk.toggleMeeting();assert(desk.next(0)==865 && desk.next(1)==910);log("continue");
  for(int m=821;m<1165;m++) {
    jump(m);
    bool stand=desk.due(1);
    if(desk.due(0)){desk.complete(0);log("drink");assert(stand==desk.due(1));}
    if(stand){desk.complete(1);log("stand");}
  }
  assert(desk.count(0)==8 && desk.reached(0) && !desk.due(0) && desk.count(1)==4);
  jump(1165);desk.endToday();log("end");
  assert(desk.phase()==Workday::Stopped && !desk.next(0) && !desk.next(1));
  jump(1240);assert(!desk.due(1) && desk.start() && desk.count(1)==4);log("restart");
  jump(1330);assert(desk.dueKind()==1 && !desk.due(0));desk.endToday();
  desk.sync(20270102,5,819);assert(desk.phase()==Workday::Ready && !desk.count(1));
  assert(desk.start() && desk.next(0)==864 && desk.next(1)==909);
  desk.sync(20270102,5,864);assert(desk.due(0));desk.complete(0);
  assert(boot.restore(desk.record()));boot.sync(20270102,5,901);
  assert(boot.active() && boot.count(0)==1 && boot.next(0)==909);
  boot.sync(20270103,6,0);assert(boot.phase()==Workday::Ready && !boot.count(0));
  puts("PASS: manual variable hours, upgrade, pause, restart, goal, weekend, boot, midnight and independent timers");
}

int main() {
  manualShift();
  puts("Optional fixed schedule regression using stand interval of 60 minutes.");
  Workday desk;
  Workday::Plan autoShift;
  autoShift.manual=0;autoShift.interval[1]=60;
  assert(desk.configure(autoShift));
  const uint32_t tue=20261229;
  auto timeAt=[&](int h,int m){desk.sync(tue,1,h*60+m);};
  auto log=[&](const char* step){
    printf("%02d:%02d %-19s   %d/%d  next %02d:%02d %02d:%02d  phase %d due %d\n",
           desk.minute()/60,desk.minute()%60,step,desk.count(0),desk.count(1),
           desk.next(0)/60,desk.next(0)%60,desk.next(1)/60,desk.next(1)%60,desk.phase(),desk.dueKind());
  };
  assert(!desk.synced() && !desk.due(0));
  timeAt(9,40);assert(desk.phase()==Workday::Before); log("arrive");
  timeAt(10,0);assert(desk.next(0)==645 && desk.next(1)==660);log("start");
  desk.saved();timeAt(10,20);assert(!desk.dirty());
  timeAt(10,45);assert(desk.dueKind()==0);
  desk.snooze(0);assert(!desk.count(0) && desk.next(0)==655);log("water +10min");
  timeAt(10,55);assert(desk.dueKind()==0);desk.complete(0);log("drink");
  timeAt(11,0);assert(desk.dueKind()==1);desk.toggleMeeting();log("meeting 30min");
  assert(desk.phase()==Workday::Meeting && desk.dueKind()<0);
  timeAt(11,29);assert(!desk.due(1));
  timeAt(11,30);assert(desk.due(1));desk.complete(1);log("stand");
  timeAt(11,40);assert(desk.due(0));desk.complete(0);log("drink");
  timeAt(12,0);assert(desk.phase()==Workday::Lunch && !desk.due(0));log("lunch");
  timeAt(13,29);assert(!desk.due(0) && !desk.due(1));
  timeAt(13,30);assert(!desk.due(0) && desk.next(0)==855 && desk.next(1)==870);log("resume");
  timeAt(14,15);desk.complete(0);log("drink");
  timeAt(14,30);desk.complete(1);log("stand");
  timeAt(15,0);desk.complete(0);log("drink");
  timeAt(15,30);desk.complete(1);log("stand");
  timeAt(15,45);desk.complete(0);log("drink");
  timeAt(16,30);assert(desk.due(0) && desk.due(1));desk.complete(0);assert(desk.due(1));
  desk.complete(1);log("drink & stand");
  timeAt(17,15);desk.complete(0);log("drink");
  timeAt(17,30);desk.complete(1);log("stand");
  timeAt(18,0);desk.complete(0);assert(desk.reached(0));log("goal met");
  timeAt(18,30);desk.complete(1);log("stand");
  timeAt(18,45);assert(!desk.due(0));
  Workday overtime;
  assert(overtime.restore(desk.record()));overtime.sync(tue,1,18*60+45);
  assert(overtime.count(0)==8 && overtime.count(1)==6);
  assert(overtime.extend() && overtime.close()==1200);
  timeAt(19,0);assert(desk.phase()==Workday::After && desk.dueKind()==-1);log("finish");
  overtime.sync(tue,1,19*60+30);assert(overtime.due(1) && !overtime.due(0));
  overtime.endToday();assert(overtime.phase()==Workday::Stopped && !overtime.due(1));
  overtime.sync(20261230,2,10*60);assert(overtime.count(1)==0 && overtime.close()==1140);
  desk.sync(20270102,5,11*60);assert(desk.phase()==Workday::OffDay);
  assert(desk.extend());assert(desk.active());desk.sync(20270102,5,12*60);assert(!desk.active());
  desk.sync(20270104,0,640);assert(desk.active());desk.complete(0);
  const auto saved=desk.record();Workday boot;
  assert(boot.restore(saved));assert(boot.phase()==Workday::Unsynced && !boot.due(0));
  boot.sync(20270104,0,660);assert(boot.count(0)==1 && boot.next(0)==685);
  auto p=boot.plan();p.start=900;assert(!boot.configure(p));
  p=boot.plan();p.interval[0]=0;p.goal=0;p.interval[1]=30;
  assert(boot.configure(p));boot.sync(20270104,0,690);assert(!boot.due(0)&&boot.due(1));
  boot.sync(20270104,0,719);boot.toggleMeeting();assert(boot.meetingUntil()==720);
  boot.sync(20270104,0,850);assert(boot.next(1)==840 && !boot.due(0));
  boot.sync(20270104,0,835);assert(boot.next(1)==865);
  auto bad=saved;bad.format++;assert(!boot.restore(bad));
  puts("PASS: workday, counted actions, dual due, water goal, weekend, overtime, clock rollback, reboot, invalid settings and date reset");
}
