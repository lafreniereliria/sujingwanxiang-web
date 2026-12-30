#pragma once
#include <cmath>

// Coordinates and velocities are in screen pixels and seconds. Angles are
// clockwise radians. Each disc has unit mass and moment of inertia R^2/2.
namespace ToyPhysics {
constexpr int count = 9, size = 40;
constexpr float dt = .008f;
struct Body { float x, y, vx, vy, angle, omega; };

inline float clamp(float v, float lo, float hi) {
  return v < lo ? lo : v > hi ? hi : v;
}

// The host tests instantiate other layouts with exactly the same dynamics.
template<int N, int D> struct Discs {
  static constexpr float R = .5f * D;
  static constexpr float left = 2 + R, right = 290 - R;
  static constexpr float top = 2 + R, bottom = 301 - R;

  static void reset(Body (&b)[N]) {
    const int columns = N > 9 ? 4 : 3;
    for (int i = 0; i < N; ++i) {
      const int col = i % columns, row = i / columns;
      const int across = (N - row * columns < columns) ? N - row * columns : columns;
      const float x = 146.f + (2 * col + 1 - across) * (columns == 3 ? 44 : 33)
                      + (11 * i + 3) % 15 - 7;
      const float y = 42.f + row * 68 + (13 * i + 3) % 21 - 10;
      b[i] = {x, y, float((73 * i + 31) % 211 - 105), float(30 + (i * 47) % 78),
              0.f, (i % 2 ? -1.f : 1.f) * (2.8f + .8f * (i % 4))};
    }
  }

  // Find the closest legal center to the tap. If the projected point is
  // occupied the optimum lies on a circle, two circles, or a circle and wall.
  // This runs only on release, with no search grid or per-frame allocations.
  static void drop(Body (&b)[N], int index, float centerX, float centerY) {
    if (index < 0 || index >= N) return;
    const float x = clamp(centerX, left, right), y = clamp(centerY, top, bottom);
    float best = 1.e9f, bx = b[index].x, by = b[index].y;
    const float clearance = D + .1f;
    auto consider = [&](float px, float py) {
      if (px < left || px > right || py < top || py > bottom) return;
      const float dx = px - x, dy = py - y, dist = dx*dx + dy*dy;
      if (dist >= best) return;
      for (int j = 0; j < N; ++j) if (j != index) {
        const float u = px - b[j].x, v = py - b[j].y;
        if (u*u + v*v < D*D) return;
      }
      best = dist; bx = px; by = py;
    };
    consider(x, y);
    for (int i = 0; i < N && best > 0; ++i) if (i != index) {
      const float cx = b[i].x, cy = b[i].y;
      const float dx = x - cx, dy = y - cy, d = sqrtf(dx*dx + dy*dy);
      if (d > .0001f) consider(cx + clearance*dx/d, cy + clearance*dy/d);
      else consider(cx, cy - clearance);
      for (int side = 0; side < 2; ++side) {
        const float wx = side ? right : left, wy = side ? bottom : top;
        const float h2 = clearance*clearance - (wx - cx)*(wx - cx);
        const float w2 = clearance*clearance - (wy - cy)*(wy - cy);
        if (h2 >= 0) { const float h = sqrtf(h2); consider(wx, cy-h); consider(wx, cy+h); }
        if (w2 >= 0) { const float w = sqrtf(w2); consider(cx-w, wy); consider(cx+w, wy); }
      }
      for (int j = i + 1; j < N; ++j) if (j != index) {
        const float u = .5f*(b[j].x - cx), v = .5f*(b[j].y - cy);
        const float r2 = u*u + v*v;
        if (r2 < .0001f || r2 > clearance*clearance) continue;
        const float k = sqrtf((clearance*clearance - r2)/r2);
        consider(cx + u - k*v, cy + v + k*u);
        consider(cx + u + k*v, cy + v - k*u);
      }
    }
    b[index] = {bx, by, (146.f - bx)*.72f, -126.f, 0.f, (index % 2 ? -5.f : 5.f)};
  }

  // Contact normal points from a to b. The tangential impulse is limited
  // by Coulomb friction. Both discs receive torque of the same sign.
  static bool pair(Body& a, Body& b) {
    float nx = b.x - a.x, ny = b.y - a.y;
    const float d2 = nx*nx + ny*ny;
    if (d2 >= D*D) return false;
    const float d = sqrtf(d2);
    if (d > .0001f) { const float inv = 1.f/d; nx *= inv; ny *= inv; }
    else { nx = 1.f; ny = 0.f; }
    const float push = (D - d)*.5f;
    a.x -= push*nx; a.y -= push*ny;
    b.x += push*nx; b.y += push*ny;
    const float dx = a.vx - b.vx, dy = a.vy - b.vy;
    const float closing = dx*nx + dy*ny;
    if (closing > 0.f) {
      const float j = closing * (closing > 35.f ? .765f : .5f);
      const float slip = -dx*ny + dy*nx + R*(a.omega + b.omega);
      const float f = clamp(slip/6.f, -.18f*j, .18f*j);
      const float ix = j*nx - f*ny, iy = j*ny + f*nx;
      a.vx -= ix; a.vy -= iy; b.vx += ix; b.vy += iy;
      a.omega -= 2.f*f/R; b.omega -= 2.f*f/R;
    }
    return true;
  }

  static void hit(Body& a, float nx, float ny) {
    const float closing = a.vx*nx + a.vy*ny;
    if (closing <= 0.f) return;
    const float j = closing * (closing > 35.f ? 1.46f : 1.f);
    const float slip = -a.vx*ny + a.vy*nx + R*a.omega;
    const float f = clamp(-slip/3.f, -.23f*j, .23f*j);
    a.vx -= j*nx + f*ny; a.vy -= j*ny - f*nx;
    a.omega += 2.f*f/R;
  }

  static bool walls(Body& a) {
    bool touched = false;
    if (a.x < left) { a.x = left; hit(a,-1,0); touched = true; }
    if (a.x > right) { a.x = right; hit(a,1,0); touched = true; }
    if (a.y < top) { a.y = top; hit(a,0,-1); touched = true; }
    if (a.y > bottom) { a.y = bottom; hit(a,0,1); touched = true; }
    return touched;
  }

  static void step(Body (&b)[N], float gx, float gy) {
    const bool level = gx == 0.f && gy == 0.f;
    const float damping = 1.f - dt*(level ? 4.1f : .90f);
    for (auto& a : b) {
      a.vx = (a.vx + 760.f*gx*dt)*damping;
      a.vy = (a.vy + 760.f*gy*dt)*damping;
      a.omega *= damping;
      const float speed2 = a.vx*a.vx + a.vy*a.vy;
      if (speed2 > 560.f*560.f) {
        const float scale = 560.f/sqrtf(speed2);
        a.vx *= scale; a.vy *= scale;
      }
      a.x += a.vx*dt; a.y += a.vy*dt;
    }
    // Bound travel to 4.48 px per substep. Iterate contacts so wall clamping
    // and load from the next disc above do not leave stacks interpenetrating.
    for (int pass = 0; pass < 6; ++pass) {
      bool touched = false;
      for (int i = 0; i < N; ++i)
        for (int j = i + 1; j < N; ++j) touched |= pair(b[i], b[j]);
      for (auto& a : b) touched |= walls(a);
      if (!touched) break;
    }
    for (auto& a : b) {
      const float speed2 = a.vx*a.vx + a.vy*a.vy;
      if (level && speed2 < 1.f) a.vx = a.vy = 0.f;
      // A loaded pile can acquire tiny alternating friction impulses even
      // after all centers have stopped moving. Do not keep spinning the art.
      if (speed2 < 64.f && fabsf(a.omega) < .24f) a.omega = 0.f;
      a.omega = clamp(a.omega,-26.f,26.f);
      a.angle += a.omega*dt;
      constexpr float tau = 6.28318530718f;
      if (a.angle >= tau) a.angle -= tau;
      if (a.angle < 0.f) a.angle += tau;
    }
  }
};

using Layout = Discs<count,size>;
inline void reset(Body (&b)[count]) { Layout::reset(b); }
inline void drop(Body (&b)[count], int i, float x, float y) { Layout::drop(b,i,x,y); }
inline void step(Body (&b)[count], float gx, float gy) { Layout::step(b,gx,gy); }
} // namespace ToyPhysics
