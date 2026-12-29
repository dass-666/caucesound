#include "cs/DrumMap.h"
#include "cs/Project.h"
#include "cs/Smf.h"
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
  std::cout<<out.dump(1)<<"\n";
}
