# The prototype's own three cars, finished

Fandango, Sweet 16 II and Jester (`src/game/Port_ProtoCars.c`) against the release's 33 cars, all
measured in their packs. "Release" is the value every car has unless a range is given.

| | Release | As the prototype has them | Now |
| --- | --- | --- | --- |
| Nitrous trails off the rear tyres | 2 | none | release's, on their own wheels |
| Exhaust flames | at the pipes | Fandango, Jester at their side pipes; Sweet 16 II none | the same places; Sweet 16 II's 16 stacks |
| Nitrous sounds, engine idling | 2, 1 | none | release's |
| Cameras (split screen) | 3 (2) | 6 (3): three alike, in-car, orbit, zoom | release's, in-car height per car |
| Stunt points, pitch / roll / spin | 120 / 100 / 60 | 75 / 60 / 35 | release's |
| Landings scored from / to | 100 / 1100 ms | 10 / 650 ms | release's |
| How fast they turn over in the air | 1.8 - 2.6 | 1.9, 1.95, 2.2 | theirs |
| A bump that knocks the item off | 900 | 1 | release's |
| Ramming damage | 0.04 - 0.15 | 0.02 | 0.05, Fandango 0.06 |
| Engine sound's range (rpm) | 14000 - 22000 | 1 | release's |
| Explosion of a computer's car | yes | none | release's |
| Headlights | 22 of 33 cars | none | at their lamps |
| Brake lights | at the lamps | Jester: red blocks under them | at the lamps |
| HUD | round, cars left | an earlier one without | release's |
| Shadow | edge lists | a plain mesh, not drawn | edges worked out from the mesh |

Mass, engine, tyres, health and stat bars were within the release's range and are theirs. Jester's
body sits 0.3 further back: with nitrous held from the start it went over onto its roof, where the
release's short cars (28, 23) stand on their tail and come down again.

Taken from: At-A-Tude (1) for Fandango and Jester, Rigor Motor (18) for Sweet 16 II (the same box, side
stacks too). `HWVX_PROTO_UNFINISHED=1` (`proto_unfinished=1` in sources.cfg) leaves them as they
were. Mode "replace" does too: there every car is the prototype's. The shadow is for all 36.
