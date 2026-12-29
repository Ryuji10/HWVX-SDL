"""An engine spec -> a script for the simulator. Angles in degrees of the crank, 720 a cycle."""
def inline(order, step=None):
    n=len(order); step=step or 720.0/n
    fire={c:k*step for k,c in enumerate(order)}
    return [dict(bank=0,fire=fire[c]) for c in range(1,n+1)]
def vee(order, gaps=None):
    """odd cylinders on bank 0, even on bank 1; gaps: the angle of each firing"""
    n=len(order); at=gaps or [k*720.0/n for k in range(n)]
    fire={c:at[k] for k,c in enumerate(order)}
    return [dict(bank=(c-1)%2,fire=fire[c]) for c in range(1,n+1)]
def halves(order, gaps=None):
    """1..n/2 on bank 0, the rest on bank 1"""
    n=len(order); at=gaps or [k*720.0/n for k in range(n)]
    fire={c:at[k] for k,c in enumerate(order)}
    return [dict(bank=int(c>n//2),fire=fire[c]) for c in range(1,n+1)]

def script(s):
    c=s['cyl']; n=len(c); v=s.get('angle',0); cc=s['bore']**2*0.7854*s['stroke']/1000.0; L=cc*n/1000
    banks=sorted({x['bank'] for x in c}); bang={0:-v/2.0,1:v/2.0} if len(banks)>1 else {0:0.0}
    red=s['red']; q=s.get('flow',1.0)*(cc/500.0)**0.8*(red/6500.0)**0.75
    rod=s['stroke']*1.65; ch=s['stroke']*0.38; o=[]
    a=o.append
    a('import "engine_sim.mr"\nunits units()\nconstants constants()\nimpulse_response_library ir_lib()\nlabel cycle(2 * 360 * units.deg)')
    a('private node wires {'+''.join(f' output wire{i}: ignition_wire();' for i in range(n))+' }')
    a('private node eng {\n alias output __out: engine;\n wires wires()')
    a(f' engine engine(name: "{s["name"]}", starter_torque: {max(120,90*L):.0f} * units.lb_ft, starter_speed: 300 * units.rpm, redline: {red} * units.rpm, fuel: fuel(max_burning_efficiency: {s.get("burn",0.9)}, burning_efficiency_randomness: {s.get("rough",0.3)}, low_efficiency_attenuation: {s.get("lowatt",0.6)}, max_turbulence_effect: 2.5, max_dilution_effect: 5.0), throttle_gamma: 1.0, simulation_frequency: 20000)')
    a(f' label bore({s["bore"]} * units.mm)\n label stroke({s["stroke"]} * units.mm)')
    a(f' crankshaft c0(throw: stroke / 2, flywheel_mass: 12 * units.kg, mass: {8+5*L:.1f} * units.kg, friction_torque: {2+2.2*L:.1f} * units.lb_ft, moment_of_inertia: disk_moment_of_inertia(mass: {20+8*L:.1f} * units.kg, radius: 0.15 * units.m), position_x: 0.0, position_y: 0.0, tdc: 90 * units.deg - ({v} * units.deg) / 2.0)')
    for i,x in enumerate(c):
        j=(x['fire']+(bang[x['bank']]-bang[0]))%360
        a(f' rod_journal rj{i}(angle: {j:.3f} * units.deg)\n c0.add_rod_journal(rj{i})')
    a(f' piston_parameters pp(mass: {cc*0.75:.0f} * units.g, blowby: k_28inH2O(0.05), compression_height: {ch:.2f} * units.mm, wrist_pin_position: 0.0, displacement: 0.0)')
    a(f' connecting_rod_parameters cr(mass: {cc*1.0:.0f} * units.g, moment_of_inertia: rod_moment_of_inertia(mass: {cc*1.0:.0f} * units.g, length: {rod:.2f} * units.mm), center_of_mass: 0.0, length: {rod:.2f} * units.mm)')
    a(f' cylinder_bank_parameters bp(bore: bore, deck_height: {s["stroke"]/2+rod+ch:.3f} * units.mm)')
    a(f' intake intake(plenum_volume: {max(0.6,L*0.45):.2f} * units.L, plenum_cross_section_area: {12+4*L:.1f} * units.cm2, intake_flow_rate: k_carb({s.get("carb",1.0)*L*red/6500*170:.0f}), runner_flow_rate: k_carb({190*q:.0f}), runner_length: {s.get("runner",10)} * units.inch, idle_flow_rate: k_carb(0.0), idle_throttle_plate_position: {s.get("idleplate",0.9965)}, velocity_decay: 0.5)')
    ex=s.get('primary',26)
    a(f' exhaust_system_parameters es(outlet_flow_rate: k_carb({230*L*red/6500+250:.0f}), primary_tube_length: {ex} * units.inch, primary_flow_rate: k_carb({330*q:.0f}), velocity_decay: {s.get("exdecay",1.0)})')
    groups=s.get('groups') or [x['bank'] for x in c]
    for g in sorted(set(groups)): a(f' exhaust_system ex{g}(es, audio_volume: 1.0, length: 100 * units.inch, impulse_response: ir_lib.default_0)')
    for b in banks: a(f' cylinder_bank b{b}(bp, angle: {bang[b]} * units.deg)')
    head=s.get('uneven') or [((i*5)%n)*0.35 for i in range(n)]; att=s.get('att') or [1.0-0.05*((i*3)%4) for i in range(n)]
    dur=s.get('dur',220); lift=s.get('lift',11.0); lc=s.get('lobe',112); lce=s.get('lobe_ex',lc)
    a(f' harmonic_cam_lobe il(duration_at_50_thou: {dur} * units.deg, gamma: 1.1, lift: {lift} * units.mm, steps: 200)\n harmonic_cam_lobe el(duration_at_50_thou: {s.get("dur_ex",dur+4)} * units.deg, gamma: 1.1, lift: {lift} * units.mm, steps: 200)')
    for kind,hi in (('intf',285),('exf',232)):
        a(f' function {kind}(50 * units.thou)\n {kind}'+''.join(f'.add_flow_sample({l*50}, {hi*q*min(1,(l*1.27/11.0))**0.8:.1f})' for l in range(13)))
    for b in banks:
        a(f' camshaft_parameters cp{b}(advance: 0.0, base_radius: 18 * units.mm)\n camshaft ic{b}(cp{b}, lobe_profile: il)\n camshaft xc{b}(cp{b}, lobe_profile: el)')
        for i,x in enumerate(c):
            if x['bank']!=b: continue
            a(f' xc{b}.add_lobe((360 - {lce} + {x["fire"]:.3f}) * units.deg)\n ic{b}.add_lobe((360 + {lc} + {x["fire"]:.3f}) * units.deg)')
            a(f' b{b}.add_cylinder(piston: piston(pp, blowby: k_28inH2O(0.05)), connecting_rod: connecting_rod(cr), rod_journal: rj{i}, intake: intake, exhaust_system: ex{groups[i]}, ignition_wire: wires.wire{i}, sound_attenuation: {att[i]:.3f}, primary_length: {head[i]:.2f} * units.inch)')
        cr=s.get('comp',10.0); cv=cc/(cr-1)
        a(f' b{b}.set_cylinder_head(generic_cylinder_head(chamber_volume: {cv:.1f} * units.cc, intake_runner_volume: {cc*0.3:.0f} * units.cc, intake_runner_cross_section_area: {13*q:.1f} * units.cm2, exhaust_runner_volume: {cc*0.12:.0f} * units.cc, exhaust_runner_cross_section_area: {10*q:.1f} * units.cm2, intake_port_flow: intf, exhaust_port_flow: exf, valvetrain: standard_valvetrain(intake_camshaft: ic{b}, exhaust_camshaft: xc{b}), flip_display: false))')
        a(f' engine.add_cylinder_bank(b{b})')
    a(' engine.add_crankshaft(c0)\n function tc(1000 * units.rpm)\n tc'+''.join(f'.add_sample({r} * units.rpm, {d} * units.deg)' for r,d in ((0,12),(1000,14),(2000,22),(3000,28),(4000,32),(5000,34),(6000,36),(8000,38),(12000,40),(16000,40))))
    a(f' ignition_module ign(timing_curve: tc, rev_limit: {red*3} * units.rpm, limiter_duration: 0.1)\n ign'+''.join(f'.connect_wire(wires.wire{i}, ({x["fire"]:.3f} / 720.0) * cycle)' for i,x in enumerate(c)))
    a(' engine.add_ignition_module(ign)\n}')
    a('private node veh { alias output __out: vehicle(mass: 3000 * units.lb, drag_coefficient: 0.4, cross_sectional_area: 2.0 * units.m2, diff_ratio: 3.4, tire_radius: 12 * units.inch, rolling_resistance: 200 * units.N); }\nprivate node trans { alias output __out: transmission(max_clutch_torque: 1000 * units.lb_ft).add_gear(3.0); }')
    a('public node main {\n set_engine(eng())\n set_vehicle(veh())\n set_transmission(trans())\n}\nmain()')
    return '\n'.join(o)
