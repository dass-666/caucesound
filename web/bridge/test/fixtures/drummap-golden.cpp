#include "cs/DrumMap.h"
#include "cs/Project.h"
#include "cs/Smf.h"
#include "cs/Midi.h"
#include <nlohmann/json.hpp>
#include <iostream>
using nlohmann::json;
int main(){
  json out=json::object(); json kits=json::array();
  for(int k=0;k<11;k++){ cs::TrackModel t; t.kind="drums"; t.instrument.type="cs.drums"; t.instrument.state=json{{"kit",k}}.dump();
    auto m=cs::resolveDrumMap(t); json lanes=json::array();
    for(auto&l:m.lanes) lanes.push_back({{"name",l.name},{"role",l.role},{"gmNote",l.gmNote},{"match",l.match},{"nameSource",l.nameSource},{"gmName",l.gmName}});
    kits.push_back({{"kitId",m.kitId},{"kitName",m.kitName},{"source",m.source},{"namesKnown",m.namesKnown},{"lanes",lanes}}); }
  out["kits"]=kits;
  { cs::TrackModel t; t.kind="drums"; auto m=cs::resolveDrumMap(t); json lanes=json::array();
    for(auto&l:m.lanes) lanes.push_back({{"name",l.name},{"role",l.role},{"gmNote",l.gmNote},{"match",l.match},{"nameSource",l.nameSource}});
    out["unknown"]={{"source",m.source},{"namesKnown",m.namesKnown},{"lanes",lanes}}; }
  json a=json::array(); for(auto s:{"Melodía","Ñandú 808","Voz · doble","Café—x","A\tB"}) a.push_back({s,cs::asciiText(s)}); out["ascii"]=a;
  // Patrón con swing y redobles, recortado a un largo que no es múltiplo del patrón (clipNotesAbsolute).
  { cs::DrumPattern pat; pat.steps=16; pat.swing=0.37f; pat.lanes.assign(8,std::vector<int>(16,0)); pat.rolls.assign(8,std::vector<int>(16,0));
    for(int s=0;s<16;s++){ pat.lanes[3][s]= s%2?70:95; } pat.lanes[0][0]=120; pat.lanes[0][10]=110; pat.lanes[1][4]=115; pat.lanes[1][12]=100;
    pat.rolls[3][14]=3; pat.rolls[1][12]=4; pat.rolls[3][7]=2;
    cs::MidiClipModel c; c.start=0; c.length=3*4*cs::kPpq+700; c.patternId="p";
    std::vector<cs::AbsNote> v; cs::clipNotesAbsolute(c,&pat,v); json a=json::array();
    for(auto&n:v) a.push_back({n.start,n.end,n.key-36,n.velocity}); out["pattern"]=a; }
  { cs::MidiClipModel c; c.start=0; c.length=4*cs::kPpq; cs::MidiNote m; m.key=60; m.velocity=90; m.start=100; m.length=5000; c.notes.push_back(m);
    m.start=4000; c.notes.push_back(m); m.start=200; m.length=240; m.key=64; c.notes.push_back(m);
    std::vector<cs::AbsNote> v; cs::clipNotesAbsolute(c,nullptr,v); json a=json::array();
    for(auto&n:v) a.push_back({n.start,n.end,n.key,n.velocity}); out["notes"]=a; }
  std::cout<<out.dump(1)<<"\n";
}
