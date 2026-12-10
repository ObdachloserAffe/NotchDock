#pragma once
#include <string_view>

namespace controller_web {
inline constexpr std::string_view trackpadScript = R"JS(
const limit = (value, min, max) => Math.max(min, Math.min(max, value));
const sensitivity = value => Number.isFinite(value) ? limit(value, 0.5, 3) : 1;
const scaleMotion = (dx, dy, gain) => [dx * sensitivity(gain), dy * sensitivity(gain)];

class Trackpad {
 constructor(emit) {
  this.emit = emit;
  this.contacts = new Map();
  this.reset();
 }
 reset() {
  this.contacts.clear();
  this.rebase();
 }
 rebase() {
  this.delta = [0, 0];
  this.travel = 0;
  this.anchor = this.center();
 }
 center() {
  let x = 0, y = 0;
  for (const point of this.contacts.values()) { x += point.x; y += point.y; }
  return this.contacts.size ? [x / this.contacts.size, y / this.contacts.size] : [0, 0];
 }
 down(id, type, x, y, now) {
  if (this.contacts.has(id) || (this.contacts.size && (type !== 'touch' || this.type !== 'touch'))) return false;
  if (!this.contacts.size) {
   this.type = type;
   this.started = now;
   this.canTap = true;
  } else this.canTap = false;
  this.contacts.set(id, {x, y});
  this.rebase();
  return true;
 }
 move(id, x, y, gain) {
  if (!this.contacts.has(id)) return;
  this.contacts.set(id, {x, y});
  const center = this.center();
  const dx = center[0] - this.anchor[0], dy = center[1] - this.anchor[1];
  this.anchor = center;
  if (this.contacts.size > 2) return;
  if (this.contacts.size === 1) this.travel += Math.hypot(dx, dy);
  const scaled = this.contacts.size === 2 ? [-dx * 3, dy * 3] : scaleMotion(dx, dy, gain);
  for (let i = 0; i < 2; ++i) this.delta[i] = limit(this.delta[i] + scaled[i], -240, 240);
 }
 flush() {
  if (!this.contacts.size || this.contacts.size > 2) return;
  // Keep fractions until they form a full Windows input unit.
  const [x, y] = this.delta.map(value => Math.trunc(limit(value, -120, 120)));
  if (!x && !y) return;
  this.delta[0] -= x;
  this.delta[1] -= y;
  this.emit(this.contacts.size === 2 ? 'scroll' : 'move_rel', x, y);
 }
 end(id, cancelled, now) {
  if (!this.contacts.has(id)) return false;
  const tap = !cancelled && this.contacts.size === 1 && this.canTap &&
   this.travel < 5 && now - this.started < 350;
  if (cancelled) this.canTap = false;
  else this.flush();
  this.contacts.delete(id);
  this.rebase();
  return tap;
 }
}
)JS";
}
