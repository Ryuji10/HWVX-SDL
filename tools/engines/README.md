# Making the engine sounds

`assets/engines/*.ogg` come from here. A motor is a line in `specs.py` (cylinders and their firing
order, bore and stroke, camshaft, compression, exhaust, idle, red line); how it is heard is a line in
`voices.py` and in `tuned.json`. The three jet cars have a motor like the others, and a turbine over it
from `jet.py`.

Once, on Linux or macOS with CMake, clang, flex, bison, Boost, ffmpeg and Python (numpy, scipy,
soundfile):

```sh
cd tools/engines
git clone https://github.com/ange-yaghi/engine-sim && cd engine-sim
git checkout 85f7c3b959a908ed5232ede4f1a4ac7eafe6b630
git submodule update --init dependencies/submodules/{simple-2d-constraint-solver,csv-io,piranha}
patch -p1 --binary < ../render/engine-sim-linux.patch     # builds without its window, hands out the pulses
cd .. && CXX=clang++ cmake -S render -B render/build && cmake --build render/build
```

Then, for every car or the ones named:

```sh
python3 gen.py 'Muscle Tone'     # runs the motor: work/Muscle_Tone/raw_<rpm>_<on|off>.f32
python3 pack.py 'Muscle Tone'    # shapes the sound and writes assets/engines/Muscle Tone.ogg
```

Only `pack.py` is needed after a change to `voices.py`, `tuned.json` or `jet.py`. `ENGINE_SIM` and
`ENGINE_WORK` name other folders for the simulator and the pulses.

`tuned_jets.json` is the turbines. `tuned.json` was found by a search per car: settings tried at
random around a start, each scored by how much YAMNet (a classifier of 521 kinds of sound) took the
loops for a car, an engine, and the kind the car should be (a truck, a race car, a motorcycle), and
not for a whistle, a synthesizer or a power tool. It wins over `voices.py`.

`trace.py` writes a made-up drive and `drive.c` plays one through the game's own player without the
game (the build line is at its top). `HWVX_ENGINELOG=1` makes the game log a real one.
