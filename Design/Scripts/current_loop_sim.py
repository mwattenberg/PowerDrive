import math
Ts=1e-5
def run(R_true=1.5,L_true=2.5e-3,R_hat=1.5,L_hat=2.5e-3,fc=1000.0,ki=0.0,steps=400,iref=0.5,vbus=24.0,label=''):
    kp=L_hat*2*math.pi*fc
    a=math.exp(-R_true*Ts/L_true); b=(1-a)/R_true
    i=0.0; v_prev=0.0; integ=0.0
    hist=[]
    for k in range(steps):
        ref=iref if k>=10 else 0.0
        err=ref-i
        v=R_hat*ref+kp*err+integ
        sat=False
        vlim=vbus*0.94*0.98
        if abs(v)>vlim: v=math.copysign(vlim,v); sat=True
        if ki>0 and not sat:
            integ+=ki*err*Ts; integ=max(-0.25*vlim,min(0.25*vlim,integ))
        # plant: voltage computed now is applied one period later
        i=a*i+b*v_prev
        v_prev=v
        hist.append(i)
    peak=max(hist); final=hist[-1]
    # 2% settling time after step
    st=next((k-10 for k in range(10,steps) if all(abs(h-iref)<0.02*iref for h in hist[k:])),None)
    print(f'{label:34s} fc={fc:6.0f}  peak={peak/iref*100:6.1f}%  final={final/iref*100:7.2f}%  settle(2%)={None if st is None else st*Ts*1e6:>6} us')
run(label='ideal model')
run(R_hat=1.2,label='R 20% low (R_hat 1.2 vs 1.5)')
run(R_hat=1.8,label='R 20% high')
run(L_hat=2.0e-3,label='L 20% low (gain low)')
run(L_hat=3.0e-3,label='L 20% high (gain high)')
run(R_hat=1.2,ki=2000,label='R 20% low + ki=2000')
for fc in (500,1000,2000,3000,5000): run(fc=fc,label='bandwidth sweep')
run(L_true=0.5e-3,L_hat=2.5e-3,fc=1000,label='L 5x too big in model (unstable?)')
run(L_true=0.1e-3,L_hat=0.1e-3,R_true=0.3,R_hat=0.3,fc=1000,label='100uH drone-class motor')
