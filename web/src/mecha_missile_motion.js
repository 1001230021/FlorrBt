export const MECHA_MISSILE_THRUST_HZ = 2.5;
export const MECHA_MISSILE_FRAME_COUNT = 24;

// Shared absolute timebase keeps world, projectile and live slot flame in phase.
export function mechaMissileFrame(time = 0) {
  const cycle=(Number.isFinite(time)?time:0)*MECHA_MISSILE_THRUST_HZ;
  return Math.floor(((cycle%1+1)%1)*MECHA_MISSILE_FRAME_COUNT+1e-8)%MECHA_MISSILE_FRAME_COUNT;
}
export function mechaMissileFrameTime(frame) {
  return ((Math.floor(frame)%MECHA_MISSILE_FRAME_COUNT)+MECHA_MISSILE_FRAME_COUNT)%MECHA_MISSILE_FRAME_COUNT /
    (MECHA_MISSILE_THRUST_HZ*MECHA_MISSILE_FRAME_COUNT);
}
export function mechaMissileThrust(frame) {
  const phase=frame*Math.PI*2/MECHA_MISSILE_FRAME_COUNT;
  return {length:.82+.62*(.5+.5*Math.sin(phase))+.04*Math.sin(phase*3+.4),
    width:.92+.11*Math.sin(phase*2+.7)};
}
