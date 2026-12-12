#include "replay.h"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <stdexcept>

void require(bool ok, const char* message) { if(!ok) throw std::runtime_error(message); }
int main() {
    try {
        std::ifstream input(FIXTURE_EXAMPLE); require(bool(input), "open example");
        auto fixture=renderer_fixture::read(input);
        auto scene=renderer_replay::decode(fixture);
        require(scene.width==64 && scene.height==64 && scene.frames.size()==2, "profile");
        require(scene.vertices.size()==4 && scene.indices==std::vector<std::uint32_t>({0,1,2,0,2,3}), "geometry");
        auto& pip=scene.frames[1].passes[2];
        require(pip.draws[0].current[12]==0.5f && pip.draws[0].previous[12]==0.75f, "row vector transforms");
        require(pip.draws[0].first_index==0 && pip.draws[0].index_count==6 && pip.draws[0].base_vertex==0, "range");
        require(pip.clear_color[3]==255 && pip.clear_depth==1 && pip.draws[1].fallback_reason=="unsupported_material", "clear and fallback");
        auto result=renderer_replay::metadata(scene.frames[1]);
        require(result.main_history==0 && result.pip_history==0 && result.passes[2].draws.empty() && result.passes[2].skipped.empty() && result.passes[2].image.pixels.empty(), "metadata");
        pip.history=1;
        require(renderer_replay::metadata(scene.frames[1]).pip_history==1, "history follows records");
        auto stale=fixture;
        auto pass=std::find_if(stale.records.begin(),stale.records.end(),[](const auto& r){ return r.kind=="pass" && r.fields[2]=="0"; });
        require(pass!=stale.records.end(), "find history"); pass->fields[2]="1";
        bool rejected=false; try { renderer_replay::decode(stale); } catch(const std::runtime_error&) { rejected=true; }
        require(rejected,"stale history rejected");
        auto expect_rejected=[](const renderer_fixture::Fixture& f, const char* message) {
            bool rejected=false; try { renderer_replay::decode(f); } catch(const std::runtime_error&) { rejected=true; }
            require(rejected,message);
        };
        auto stale_view=fixture;
        auto history_pass=std::find_if(stale_view.records.begin(),stale_view.records.end(),[](const auto& r){ return r.kind=="pass" && r.fields[0]=="pip" && r.fields[2]=="0"; });
        require(history_pass!=stale_view.records.end(),"find pip history");
        (history_pass+1)->fields[16]="2";
        expect_rejected(stale_view,"stale previous view rejected");
        auto stale_world=fixture;
        auto history_pip=std::find_if(stale_world.records.begin(),stale_world.records.end(),[](const auto& r){ return r.kind=="pass" && r.fields[0]=="pip" && r.fields[2]=="0"; });
        (history_pip+3)->fields[28]="0.5";
        expect_rejected(stale_world,"stale previous world rejected");
        auto ambiguous=fixture;
        auto first_draw=std::find_if(ambiguous.records.begin(),ambiguous.records.end(),[](const auto& r){ return r.kind=="draw"; });
        auto second_draw=first_draw+3;
        *second_draw=*first_draw;
        expect_rejected(ambiguous,"ambiguous prior draw rejected");
        auto missing=fixture;
        auto prior_draw=std::find_if(missing.records.begin(),missing.records.end(),[](const auto& r){ return r.kind=="draw"; });
        auto prior_pass=prior_draw-2;
        prior_pass->fields[17]="1";
        missing.records.erase(prior_draw+3,prior_draw+6);
        expect_rejected(missing,"missing history draw rejected");
        auto changed=fixture;
        auto first=std::find_if(changed.records.begin(),changed.records.end(),[](const auto& r){ return r.kind=="draw"; });
        std::swap_ranges(first,first+3,first+3);
        rejected=false; try { renderer_replay::decode(changed); } catch(const std::runtime_error&) { rejected=true; }
        require(rejected,"changed order rejected");
        auto unsupported=fixture; unsupported.records[1].fields[0]="32";
        rejected=false; try { renderer_replay::decode(unsupported); } catch(const std::runtime_error&) { rejected=true; }
        require(rejected,"unsupported viewport rejected");
        std::cout << "replay tests passed\n"; return 0;
    } catch(const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
