// An orbit camera with z up: a target, a distance, and the direction from the target to the eye as a yaw and a pitch.

/** As the renderer's perspective camera has it by default: the vertical field of view, in radians. */
const defaultFov = 0.8
/* At 90° the renderer takes +y as up, whatever the yaw: the picture would spin when orbiting over the top. */
const pitchLimit = (89.9 * Math.PI) / 180
const degrees = Math.PI / 180

/** The yaw and pitch that look as each of the renderer's named views does. */
export const directions = {
  iso: [-45, 35.264],
  front: [-90, 0],
  back: [90, 0],
  left: [180, 0],
  right: [0, 0],
  top: [-90, 90],
  bottom: [-90, -90],
}

export class Orbit {
  target = [0, 0, 0]
  distance = 10
  /** Of the sphere last framed; the zoom stays between a hundredth and twenty times it. */
  radius = 1
  yaw = 0
  pitch = 0
  fov = defaultFov

  lookAs(view) {
    this.fov = defaultFov
    const [yaw, pitch] = directions[view]
    this.yaw = yaw * degrees
    this.pitch = clamp(pitch * degrees, pitchLimit)
  }

  /** Puts the sphere around the boxes of @p objects into the picture. An empty scene gives a unit cube. */
  frame(objects) {
    const boxes = objects.map((o) => o.bounds).filter(Boolean)
    const min = [0, 1, 2].map((i) => Math.min(...boxes.map((b) => b.min[i])))
    const max = [0, 1, 2].map((i) => Math.max(...boxes.map((b) => b.max[i])))
    const radius = boxes.length ? Math.hypot(...max.map((v, i) => v - min[i])) / 2 : 1
    this.target = boxes.length ? max.map((v, i) => (v + min[i]) / 2) : [0, 0, 0]
    this.radius = Math.max(radius, 1e-4)
    this.distance = (this.radius / Math.sin(this.fov / 2)) * 1.05
  }

  /**
   * Takes over from a camera that `render` reports, keeping its picture but for its roll and an orthographic view. It
   * turns about where its axis first enters an object's box, or else at the depth of what @p objects surround.
   */
  adopt({eye, target, fov = defaultFov}, objects) {
    this.fov = defaultFov
    this.frame(objects)
    const along = target.map((v, i) => v - eye[i])
    const length = Math.hypot(...along) || 1
    const direction = along.map((v) => v / length)
    const entries = objects.map((o) => o.bounds && entry(eye, direction, o.bounds)).filter((t) => t > 0)
    const middle = this.target.reduce((sum, v, i) => sum + (v - eye[i]) * direction[i], 0)
    const depth = entries.length ? Math.min(...entries) : middle > 0 ? middle : this.radius
    this.distance = Math.max(this.radius / 10, Math.min(this.radius * 20, depth))
    this.target = eye.map((v, i) => v + direction[i] * this.distance)
    this.yaw = Math.atan2(-direction[1], -direction[0])
    this.pitch = clamp(Math.asin(-direction[2]), pitchLimit)
    this.fov = fov
  }

  eye() {
    const {yaw, pitch, distance} = this
    const out = [Math.cos(pitch) * Math.cos(yaw), Math.cos(pitch) * Math.sin(yaw), Math.sin(pitch)]
    return out.map((v, i) => this.target[i] + v * distance)
  }

  turn(dx, dy) {
    this.yaw -= dx * 0.008
    this.pitch = clamp(this.pitch + dy * 0.008, pitchLimit)
  }

  /** Moves the target so that what is there follows the pointer. @p height is the picture's, in the pointer's pixels. */
  pan(dx, dy, height) {
    const perPixel = (2 * this.distance * Math.tan(this.fov / 2)) / height
    const {yaw, pitch} = this
    const right = [-Math.sin(yaw), Math.cos(yaw), 0]
    const up = [-Math.sin(pitch) * Math.cos(yaw), -Math.sin(pitch) * Math.sin(yaw), Math.cos(pitch)]
    this.target = this.target.map((v, i) => v + (up[i] * dy - right[i] * dx) * perPixel)
  }

  zoom(delta) {
    this.distance = Math.max(this.radius / 100, Math.min(this.radius * 20, this.distance * Math.exp(delta * 0.001)))
  }
}

/** How far along a ray it enters a box; undefined if it misses, or starts inside. */
function entry(from, direction, {min, max}) {
  let [near, far] = [-Infinity, Infinity]
  for (let i = 0; i < 3; i++) {
    const a = (min[i] - from[i]) / direction[i]
    const b = (max[i] - from[i]) / direction[i]
    if (Number.isNaN(a) || Number.isNaN(b)) continue
    near = Math.max(near, Math.min(a, b))
    far = Math.min(far, Math.max(a, b))
  }
  return near <= far && near > 0 ? near : undefined
}

const clamp = (v, limit) => Math.max(-limit, Math.min(limit, v))
