"""Test the production load and save functions with an in-memory Preferences store."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root=Path(__file__).resolve().parents[1]
main=(root/'src/main.cpp').read_text()
code=r"""
#include "audio_level.h"
#include <cassert>
#include <cstdio>
#include <map>
#include <string>
#include <cmath>
namespace PetUiManager { constexpr uint8_t defaultVolume=AudioLevel::normal; }
std::map<std::string,uint8_t> store;
static bool writable=true;
struct Preferences {
 bool begin(const char*,bool){return true;}
 void end(){}
 bool isKey(const char* k){return store.count(k);}
 uint8_t getUChar(const char* k,uint8_t fallback){return isKey(k)?store[k]:fallback;}
 int putUChar(const char* k,uint8_t v){if(!writable)return 0; store[k]=v;return 1;}
};
""" +main[main.index('static uint8_t loadVolume() {'):main.index('static bool previewVolume(uint8_t level) {')]+r"""
int main(){
 assert(loadVolume()==77 && store.empty());
 for(unsigned i=0;i<=130;i++){
   store["volume"]=i;
   const uint8_t pct=loadVolume();
   assert(pct<=100 && store.size()==1 && pct==loadVolume());
   const unsigned old=i && i<30 ? 30 : i;
   assert(std::abs(int((pct*13+5)/10)-int(old))<=1);
 }
 store["volume"]=108;
 assert(loadVolume()==83 && AudioLevel::gain(loadVolume())==0.70794578f*1.08f);
 for(unsigned pct=0;pct<=100;pct++){
   assert(saveVolume(pct));
   assert(loadVolume()==pct && loadVolume()==pct && store["volume"]==108);
 }
 assert(!saveVolume(101) && loadVolume()==100);
 writable=false;
 assert(!saveVolume(55) && loadVolume()==100);
 printf("PASS: legacy range, 108 to 83 with identical gain, 101 save/reload levels, invalid values, failed write and rollback key\n");
}
"""
with TemporaryDirectory() as tmp:
    test=Path(tmp)/'volume'
    subprocess.run(['clang++','-std=c++11','-O1','-fsanitize=address,undefined','-I'+str(root/'include'),'-x','c++','-','-o',str(test)],input=code,text=True,check=True)
    subprocess.run([test],check=True)
