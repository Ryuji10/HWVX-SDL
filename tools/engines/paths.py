"""Where things are: ENGINE_SIM the simulator's folder (patched and built, README.md), ENGINE_WORK for the raw pulses."""
import os
HERE=os.path.dirname(os.path.abspath(__file__))
SIM=os.environ.get('ENGINE_SIM',os.path.join(HERE,'engine-sim'))
WORK=os.environ.get('ENGINE_WORK',os.path.join(HERE,'work'))
RENDER=os.path.join(HERE,'render/build/render')
OUT=os.environ.get('ENGINE_OUT',os.path.join(HERE,'../../assets/engines'))
def key(n): return ''.join(c if c.isalnum() else '_' for c in n)
