#!/bin/bash
# usage: measure.sh label  -- average fast / slow cycles per PWM period and CPU load in OFF, open loop and HOLD
cd /c/Users/Martin/Desktop/PowerBench; pb=./target/release/pb.exe
w(){ $pb live mcu1 write $1 $2 --text >/dev/null 2>&1; }
g(){ $pb live mcu1 read $1 --text 2>&1 | grep "value:" | awk '{print $2}'; }
meas(){ c0=$(g jl_period_count); f0=$(g jl_fast_busy_cycles); s0=$(g jl_slow_busy_cycles); sleep 1.5
 c1=$(g jl_period_count); f1=$(g jl_fast_busy_cycles); s1=$(g jl_slow_busy_cycles); load=$(g jl_cpu_load_pct); st=$(g jl_state)
 python - <<PY
n=(($c1-$c0)%2**32); f=(($f1-$f0)%2**32); s=(($s1-$s0)%2**32)
print("$1: state=$st  fast %.0f cyc/period (4 ints)  slow %.0f  total %.0f = %.1f%%  (reported load $load)" % (f/n, s/n, (f+s)/n, 100*(f+s)/n/1800))
PY
}
w jl_clear_fault 1; w jl_clear_fault 0; w jl_enable 0; w jl_mode 1; sleep 1; meas "OFF      "
w jl_mode 3; w jl_ol_freq_hz 50; w jl_ol_mod 0.3; w jl_enable 1; sleep 1; meas "OPEN LOOP"
w jl_mode 1; w jl_iq_ref 0; sleep 0.3; meas "HOLD     "
w jl_enable 0
