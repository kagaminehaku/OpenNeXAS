#pragma once

#include "baldr_gear.h"

#include <vector>

namespace nexas {

// A stage of the survival mode of BALDR SKY: where it is fought and against whom. Nothing in it is chance: who comes in
// a stage follows from the stages before it. Addresses are Dive2's (2009-11-10) where nothing else is said.
struct SurvivalStage {
    struct Foe {
        int mech = 0, level = 0;
        int mind = -1;     // which of the mech's ways to fight, -1 its first
        int more = 0;      // how many of the same come after it
        bool boss = false; // comes with all its strength
    };
    int map = -1, bgm = -1;
    std::vector<Foe> foes;
};

// `stage` counts from 1. `second`: the stages of the plug-in サバイバル新規 of Dive2; DiveX has only such.
SurvivalStage survival_stage(BaldrFormat format, bool second, int stage, const BaldrGear::Tables& tables);

} // namespace nexas
