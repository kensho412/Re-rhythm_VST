"""Reference: the original TD physics/orbit_engine Python logic (TriSystem.toe base2),
run headless on the same synthetic map as EngineTest.cpp. Prints the same CSV."""
import math

WORLD, HS, R = 200.0, 20.0, 2.0
k = WORLD / 1926.0
GRAVITY, ROLL_ACCEL, ROLL_DAMP, MAX_SPEED = 490.0 * k, 5.0, 0.999, 2000.0 * k
TA, TB, TC = (-100.0, 73.0), (100.0, 73.0), (0.0, -98.0)
N = 64
A = [[0.5 + 0.25 * math.sin(x * 0.21) * math.cos(y * 0.17) + 0.004 * x for x in range(N)] for y in range(N)]
th, tw = N, N

def _edge(a, b, p): return (p[0]-a[0])*(b[1]-a[1]) - (p[1]-a[1])*(b[0]-a[0])
def _inside(px, pz, A_, B_, C_):
    p = (px, pz); e0 = _edge(A_, B_, p); e1 = _edge(B_, C_, p); e2 = _edge(C_, A_, p)
    return (e0 >= 0 and e1 >= 0 and e2 >= 0) or (e0 <= 0 and e1 <= 0 and e2 <= 0)
def _closest(px, pz, S0, S1):
    vx = S1[0]-S0[0]; vy = S1[1]-S0[1]; l2 = vx*vx+vy*vy
    if l2 <= 1e-12: return S0
    t = ((px-S0[0])*vx+(pz-S0[1])*vy)/l2; t = min(max(t, 0.0), 1.0)
    return (S0[0]+t*vx, S0[1]+t*vy)
def keepInside(px, pz, A_, B_, C_):
    if _inside(px, pz, A_, B_, C_): return (px, pz)
    a = _closest(px, pz, A_, B_); b = _closest(px, pz, B_, C_); c = _closest(px, pz, C_, A_)
    d = lambda p: (px-p[0])**2+(pz-p[1])**2
    da, db, dc = d(a), d(b), d(c)
    if da <= db and da <= dc: return a
    if db <= da and db <= dc: return b
    return c

def H(u, v):
    u = min(max(u, 0.0), 1.0); v = min(max(v, 0.0), 1.0)
    fx = u*tw-0.5; fy = v*th-0.5
    x0 = int(math.floor(fx)); y0 = int(math.floor(fy))
    x0 = min(max(x0, 0), tw-1); y0 = min(max(y0, 0), th-1)
    x1 = min(x0+1, tw-1); y1 = min(y0+1, th-1)
    tx = min(max(fx-x0, 0.0), 1.0); ty = min(max(fy-y0, 0.0), 1.0)
    a = A[y0][x0]*(1-tx)+A[y0][x1]*tx
    b = A[y1][x0]*(1-tx)+A[y1][x1]*tx
    return a*(1-ty)+b*ty
def Yworld(x, z): return H(x/WORLD+0.5, -z/WORLD+0.5)*HS
def slope(x, z):
    e = WORLD/tw
    return (Yworld(x+e, z)-Yworld(x-e, z))/(2*e), (Yworld(x, z+e)-Yworld(x, z-e))/(2*e)

def cross2(ax, ay, bx, by): return ax*by-ay*bx
def raySeg(Px, Py, dx, dy, S0, S1):
    sx, sy = S1[0]-S0[0], S1[1]-S0[1]; d = cross2(dx, dy, sx, sy)
    if abs(d) < 1e-6: return None
    qx, qy = S0[0]-Px, S0[1]-Py
    t = cross2(qx, qy, sx, sy)/d; u = cross2(qx, qy, dx, dy)/d
    return (Px+t*dx, Py+t*dy) if (t >= 0 and 0 <= u <= 1) else None
def pickRay(Px, Py, dx, dy, S0, S1):
    p1 = raySeg(Px, Py, dx, dy, S0, S1); p2 = raySeg(Px, Py, -dx, -dy, S0, S1)
    if p1 and p2:
        return p1 if (p1[0]-Px)**2+(p1[1]-Py)**2 <= (p2[0]-Px)**2+(p2[1]-Py)**2 else p2
    return p1 or p2
def computeHJI(Px, Py, A_, B_, C_):
    return (pickRay(Px, Py, C_[0]-B_[0], C_[1]-B_[1], A_, B_),
            pickRay(Px, Py, A_[0]-B_[0], A_[1]-B_[1], C_, A_),
            pickRay(Px, Py, C_[0]-A_[0], C_[1]-A_[1], B_, C_))
def dist(a, b): return math.hypot(a[0]-b[0], a[1]-b[1])

P = keepInside(-40.0, 30.0, TA, TB, TC)
pos = [P[0], HS+R+30.0, P[1]]; vxz = [0.0, 0.0]; vy = 0.0
dt = 1/60.0; period = 2.0; phase = 0.0; lastseg = -1; events = 0
print("frame,x,y,z,seg,event")
for f in range(1200):
    groundY = Yworld(pos[0], pos[2]) + R
    if pos[1] <= groundY + 0.5:
        sx, sz = slope(pos[0], pos[2])
        vxz[0] += -sx*ROLL_ACCEL*dt; vxz[1] += -sz*ROLL_ACCEL*dt
        vxz[0] *= ROLL_DAMP; vxz[1] *= ROLL_DAMP
        sp = math.hypot(vxz[0], vxz[1])
        if sp > MAX_SPEED: vxz[0] *= MAX_SPEED/sp; vxz[1] *= MAX_SPEED/sp
        pos[1] = groundY; vy = 0.0
    else:
        vxz[0] *= 0.999; vxz[1] *= 0.999; vy -= GRAVITY*dt
    pos[0] += vxz[0]*dt; pos[2] += vxz[1]*dt; pos[1] += vy*dt
    g2 = Yworld(pos[0], pos[2]) + R
    if pos[1] < g2: pos[1] = g2; vy = 0.0
    P = keepInside(pos[0], pos[2], TA, TB, TC)
    if (P[0]-pos[0])**2+(P[1]-pos[2])**2 > 1e-8:
        pos[0], pos[2] = P[0], P[1]; vxz[0] *= 0.5; vxz[1] *= 0.5

    phase = (phase + dt/period) % 1.0
    Hh, J, I = computeHJI(pos[0], pos[2], TA, TB, TC)
    seg = -1; ev = 0
    if Hh and J and I:
        lens = [dist(TA, J), dist(TC, I), dist(TB, Hh)]
        total = sum(lens); d = phase*total
        seg = 0 if d <= lens[0] else (1 if d <= lens[0]+lens[1] else 2)
        if seg != lastseg: lastseg = seg; ev = 1; events += 1
    print("%d,%.4f,%.4f,%.4f,%d,%d" % (f, pos[0], pos[1], pos[2], seg, ev))
import sys; print("events=%d" % events, file=sys.stderr)
