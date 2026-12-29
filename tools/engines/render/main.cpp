// render SCRIPT.mr OUT_PREFIX FREQ rpm:throttle:cycles ... : the engine held at each speed; for each, float32
// frames of [crank angle in turns of the cycle, intake manifold pressure (atm), exhaust channel 0, 1, ...]
#include ENGINE_SIM_COMPILER_H
#include "simulator.h"
#include "piston_engine_simulator.h"
#include "engine.h"
#include "constants.h"
#include "units.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <string>
extern void (*g_tap)(PistonEngineSimulator *, const double *, int);
static std::vector<float> g_out; static bool g_rec; static Engine *g_engine;
static void Tap(PistonEngineSimulator *, const double *ex, int n) {
    if (!g_rec) return;
    g_out.push_back((float)(g_engine->getOutputCrankshaft()->getCycleAngle() / (4 * constants::pi)));
    g_out.push_back((float)(g_engine->getIntake(0)->m_system.pressure() / units::pressure(1.0, units::atm)));
    for (int i = 0; i < n; ++i) g_out.push_back((float)ex[i]);
}
int main(int argc, char **argv) {
    es_script::Compiler c;
    c.initialize();
    if (!c.compile(argv[1])) { fprintf(stderr, "%s: did not compile, see error_log.log\n", argv[1]); return 1; }
    auto o = c.execute();
    if (!o.engine || !o.vehicle || !o.transmission) { fprintf(stderr, "no engine\n"); return 1; }
    Engine *e = g_engine = o.engine;
    Simulator *s = e->createSimulator(o.vehicle, o.transmission);
    const int freq = atoi(argv[3]);
    e->calculateDisplacement();
    s->setSimulationFrequency(freq);
    e->getIgnitionModule()->m_enabled = true;
    o.transmission->changeGear(-1);
    g_tap = Tap;
    srand(1);
    auto run = [&](double seconds) { long n = (long)(seconds * freq); while (n > 0) { s->startFrame(0.01); while (s->simulateStep()) if (--n <= 0) break; } };
    e->setSpeedControl(0.1); s->m_starterMotor.m_enabled = true; run(0.6); s->m_starterMotor.m_enabled = false;
    s->m_dyno.m_enabled = s->m_dyno.m_hold = true;
    fprintf(stderr, "%s: %d cylinders, %.2f L, %d exhausts\n", e->getName().c_str(), e->getCylinderCount(), units::convert(e->getDisplacement(), units::L), e->getExhaustSystemCount());
    for (int i = 4; i < argc; ++i) {
        double rpm, thr; int cyc;
        if (sscanf(argv[i], "%lf:%lf:%d", &rpm, &thr, &cyc) != 3) return 1;
        s->m_dyno.m_rotationSpeed = units::rpm(rpm);
        e->setSpeedControl(thr);
        run(i == 4 ? 3.0 : 1.2);
        double cs = 120.0 / rpm;
        g_out.clear(); g_rec = true; run(cs * (cyc + 2.5)); g_rec = false;
        char name[600]; snprintf(name, sizeof name, "%s_%05d_%s.f32", argv[2], (int)rpm, thr > 0.2 ? "on" : "off");
        FILE *f = fopen(name, "wb"); fwrite(g_out.data(), 4, g_out.size(), f); fclose(f);
        fprintf(stderr, "  %s: %.0f rpm, torque %.0f lb ft, manifold %.2f atm\n", name, units::toRpm(std::abs(e->getSpeed())), units::convert(s->getFilteredDynoTorque(), units::ft_lb), e->getIntake(0)->m_system.pressure() / units::pressure(1.0, units::atm));
    }
    fflush(0); _Exit(0);
}
