#!/usr/bin/env python3
"""Exercise the actual grouped flight and skip paths with deterministic trajectories."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

source = Path(__file__).resolve().parents[2] / "OpenXcom/src/Battlescape/ProjectileFlyBState.cpp"
code = source.read_text()
header = source.with_suffix(".h").read_text()


def section(text, start, end):
    first = text.index(start)
    return text[first:text.index(end, first)]


# Use the production grouping, impact selection and cancel handler. Substitute
# a counter for vapor RNG and record the rolls at each impact instead of damage.
group = section(header, "struct GroupRound", "void startGroup()")
flight = section(code, "void ProjectileFlyBState::flyGroup(", "\n}") + "\n}"
cancel = section(code, "void ProjectileFlyBState::cancel()", "\n}") + "\n}"
advance = section(code, "else if (!_group.empty())", "\n\telse\n")

program = r'''
#include <algorithm>
#include <cassert>
#include <list>
#include <tuple>
#include <vector>

constexpr int V_OUTOFBOUNDS = 5;
struct Position { int x; Position toTile() const { return *this; } };
struct Projectile {
    int length, pos = 0;
    bool move() { if (pos == length) return false; ++pos; return true; }
    void skipTrajectory() { while (move()) {} }
    Position getPosition() const { return {pos}; }
    Position getEndPosition() const { return {length}; }
};
struct Explosion { bool animate() { return false; } };
struct Battle {
    Projectile *lead;
    int camera = -1;
    std::list<Explosion*> effects;
    Battle *getMap() { return this; }
    Projectile *getProjectile() { return lead; }
    auto *getExplosions() { return &effects; }
    bool areAllEnemiesNeutralized() { return false; }
    Battle &projectileCamera() { return *this; }
    bool steady() { return false; }
    Battle *getCamera() { return this; }
    bool isOnScreen(Position, bool, int, bool) { return false; }
    void centerOnPosition(Position p) { camera = p.x; }
};
using Hits = std::vector<std::tuple<int, int, bool>>;
struct ProjectileFlyBState {
    Battle *_parent;
    Projectile *_partner = nullptr;
    std::vector<std::pair<Projectile*, int>> _pellets, _partnerPellets;
    struct { int autoShotCounter = 0; } _action;
    bool _skipGroup = false;
''' + group + r'''
    Hits hits;
    void cancel();
    bool noMoreShotsToShoot() { return false; }
    void flyGroup(bool);
    void think() {
        if (!_parent->getMap()->getProjectile()) return;
''' + advance + r'''
    }
    void record(GroupRound &r, bool last) {
        int rolls = 0;
        for (auto &p : _group) rolls += p.projectile->pos;
        hits.emplace_back(int(&r - _group.data()), rolls, last);
    }
    void landGroupRound(GroupRound &r) {
        r.landed = true;
        if (r.impact != V_OUTOFBOUNDS) record(r, false);
    }
    void endGroup(GroupRound *carrier, bool) {
        if (carrier) record(*carrier, true);
        _group.clear();
    }
};
''' + flight + cancel + r'''

// The lead hits first, then the off-hand round and the final pellet.
// An out-of-bounds pellet must stop consuming gameplay rolls at that hit.
int main() {
    const Hits expected{{0, 7, false}, {2, 12, false}, {1, 15, true}};
    for (int click : {0, 1, 3, 5}) {
        Projectile lead{1}, pellet{5}, partner{3}, miss{10};
        Battle battle{&lead};
        ProjectileFlyBState shot{&battle};
        shot._partner = &partner;
        shot._pellets = {{&pellet, 4}};
        shot._partnerPellets = {{&miss, V_OUTOFBOUNDS}};
        shot._group = {{&lead, 4, 0, true}, {&pellet, 4, 0, false},
                       {&partner, 4, 1, true}, {&miss, V_OUTOFBOUNDS, 1, false}};
        int ticks = 0;
        while (!shot._group.empty()) {
            ++ticks;
            assert(ticks <= 6);
            if (ticks == click) {
                shot.cancel();
                shot.cancel();
                assert(battle.camera == lead.length);
            }
            shot.think();
        }
        assert(ticks == (click ? click : 6));
        assert(shot.hits == expected);
        // The next shot in a burst must still animate.
        lead.pos = 0;
        shot._group = {{&lead, 4, 0, true}};
        shot.think();
        assert(!shot._group.empty());
        shot.think();
        assert(shot._group.empty());
    }
    Projectile single{7};
    Battle battle{&single};
    ProjectileFlyBState shot{&battle};
    shot.cancel();
    assert(single.pos == single.length && battle.camera == single.length);
}
'''
with tempfile.TemporaryDirectory(prefix="projectile-skip-") as tmp:
    test = Path(tmp) / "test.cpp"
    binary = Path(tmp) / "test"
    test.write_text(program)
    compiler = shlex.split(os.environ.get("CXX", "c++"))
    subprocess.run([*compiler, "-std=c++17", "-fsanitize=undefined",
                    "-fno-sanitize-recover=all", str(test), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True, timeout=10)
print("PROJECTILE_SKIP_OK grouped impacts, vapor rolls, next shot and single projectile")
