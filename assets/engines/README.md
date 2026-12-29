# Engine sounds

One `.ogg` per car (its folder name, as in `texturepacks` and `skins`): the car's motor held at seven
speeds from idle to the red line, throttle open and shut, as loops of whole engine cycles in one
stream. The comments hold the list (`loops=on:<rpm>:<cycles>:<first sample>:<samples> ...`) and the
motor's idle, red line, turbo and exhaust pops. The three jet cars have their turbine at five speeds
beside the motor (`jet:...`), blended in as it spools up. Built into the program (CMakeLists.txt), played by
`src/port/enginesnd.c`, made by `tools/engines`.

They were made for this port with [Engine Simulator](https://github.com/ange-yaghi/engine-sim) by
Ange Yaghi: the pulses in the exhaust come from its simulation, and the exhaust systems they are
heard through are among those that come with it. Its license:

> Copyright 2022 AngeTheGreat (Ange Yaghi)
>
> Permission is hereby granted, free of charge, to any person obtaining a copy of this software and
> associated documentation files (the "Software"), to deal in the Software without restriction,
> including without limitation the rights to use, copy, modify, merge, publish, distribute,
> sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is
> furnished to do so, subject to the following conditions:
>
> The above copyright notice and this permission notice shall be included in all copies or
> substantial portions of the Software.
>
> THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT
> NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
> NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
> DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT
> OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

The turbines of the three jet cars are not from it: `tools/engines/jet.py` makes them out of noise and
tones.
