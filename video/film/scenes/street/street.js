/* Twinlane · the street: a night road seen from above and behind, the car's headlights, a person stepping off
   the kerb 31 m ahead of a car doing 61 km/h. window.MODE = 'moment' (time slows, then freezes: 1.8 s) or
   'close' (from the frozen frame the car brakes at 7 m/s2 and stops in time; the co-pilot keeps talking).
   Every frame is a pure function of t. An illustration: the real drive is shown later in the film. */
(() => {
  const MODE = window.MODE || 'moment'
  const C = window.CUES || {}
  const clamp = (x, a = 0, b = 1) => Math.min(b, Math.max(a, x))
  const lerp = (a, b, k) => a + (b - a) * k
  const win = (t, a, b) => clamp((t - a) / (b - a))
  const eo = (x) => 1 - Math.pow(1 - clamp(x), 4)
  const eio = (x) => { x = clamp(x); return x < 0.5 ? 4 * x * x * x : 1 - Math.pow(-2 * x + 2, 3) / 2 }
  const land = (x) => { x = clamp(x); const c = 1.56; return 1 + (c + 1) * Math.pow(x - 1, 3) + c * Math.pow(x - 1, 2) }
  const PXM = 34                       // world pixels per metre
  const V0 = 61 / 3.6                  // 16.94 m/s
  const GAP = 31                       // metres from the car's nose to the person at the freeze
  const W = 1920, WH = 3400            // the world plane (tilted away from the camera)
  const ROADW = 3 * 3.5 * PXM, RX0 = W / 2 - ROADW / 2, RX1 = W / 2 + ROADW / 2
  const CAR_Y = 2947                   // the car's nose, in world px (fixed; the world scrolls): about y 760 on screen
  const LANE_X = RX0 + 1.5 * 3.5 * PXM // centre of the middle lane

  // speed ramp for the moment: full speed, slowing as the person steps out, frozen on "1.8 seconds"
  const M1 = (C.moment1 || [0.5])[0], M2 = (C.moment2 || [6.72])[0]
  const rate = (t) => MODE === 'moment' ? (t < 2.0 ? 1 : t < 3.4 ? lerp(1, 0.035, eio(win(t, 2.0, 3.4))) : t < M2 + 0.1 ? 0.035 * (1 - win(t, M2 - 0.25, M2 + 0.1)) : 0) : 0
  // distance travelled, integrated numerically once (pure function of t: same answer every call)
  const DT = 1 / 240, TMAX = 14, DIST = [0]
  for (let i = 1; i <= TMAX / DT; i++) DIST.push(DIST[i - 1] + V0 * rate((i - 0.5) * DT) * DT)
  const distAt = (t) => { const x = clamp(t, 0, TMAX) / DT, i = Math.floor(x); return lerp(DIST[i], DIST[Math.min(i + 1, DIST.length - 1)], x - i) }
  const D_FREEZE = distAt(TMAX)
  // close: from the frozen frame, brake at 7 m/s2 from 61 km/h
  const B0 = (C.close1 || [0.3])[0] + 0.25, DEC = 7, TSTOP = V0 / DEC
  const closeDist = (t) => { const u = clamp(t - B0, 0, TSTOP); return V0 * u - 0.5 * DEC * u * u }
  const closeSpeed = (t) => t < B0 ? (t < 0 ? V0 : V0) : Math.max(0, V0 - DEC * (t - B0))
  const d = (t) => MODE === 'moment' ? distAt(t) : D_FREEZE + closeDist(t)
  const P_Y = D_FREEZE + GAP           // the person's position along the road, metres from the start

  const $ = (id) => document.getElementById(id)
  const NS = 'http://www.w3.org/2000/svg'
  const svg = $('world')
  const g = (parent, at = {}) => { const e = document.createElementNS(NS, 'g'); for (const k in at) e.setAttribute(k, at[k]); parent.appendChild(e); return e }
  const sv = (parent, tag, at = {}) => { const e = document.createElementNS(NS, tag); for (const k in at) e.setAttribute(k, at[k]); parent.appendChild(e); return e }
  // static layers
  sv(svg, 'rect', { x: 0, y: 0, width: W, height: WH, fill: 'url(#verge)' })
  sv(svg, 'rect', { x: RX0 - 3.2 * PXM, y: 0, width: 3.2 * PXM, height: WH, fill: '#0E141A' })    // left pavement
  sv(svg, 'rect', { x: RX1, y: 0, width: 3.2 * PXM, height: WH, fill: '#0E141A' })                // right pavement
  sv(svg, 'rect', { x: RX0, y: 0, width: ROADW, height: WH, fill: 'url(#asph)' })
  sv(svg, 'rect', { x: RX0 - 6, y: 0, width: 6, height: WH, fill: '#2B3540' })                    // kerbs
  sv(svg, 'rect', { x: RX1, y: 0, width: 6, height: WH, fill: '#2B3540' })
  sv(svg, 'rect', { x: RX0 + 14, y: 0, width: 5, height: WH, fill: '#8A949E', opacity: 0.55 })     // edge lines
  sv(svg, 'rect', { x: RX1 - 19, y: 0, width: 5, height: WH, fill: '#8A949E', opacity: 0.55 })
  const scroll = g(svg)                 // everything that moves with the road
  const DASH = 3 * PXM, GAPD = 6 * PXM, PERIOD = DASH + GAPD
  const dashes = []
  for (const lx of [RX0 + 3.5 * PXM, RX0 + 7 * PXM]) for (let i = -1; i < WH / PERIOD + 2; i++) dashes.push(sv(scroll, 'rect', { x: lx - 3.5, width: 7, height: DASH, rx: 2, fill: '#FFD400', 'data-i': i }))
  // streetlights on both pavements every 30 m, with warm pools
  const LIGHTS = []
  const LP = 30 * PXM
  for (let i = -1; i < WH / LP + 2; i++) for (const side of [-1, 1]) {
    const x = side < 0 ? RX0 - 2.2 * PXM : RX1 + 2.2 * PXM
    const grp = g(scroll)
    sv(grp, 'ellipse', { cx: x - side * 40, cy: 0, rx: 330, ry: 260, fill: 'url(#pool)' })
    sv(grp, 'circle', { cx: x, cy: 0, r: 9, fill: '#C7CED5' })
    sv(grp, 'rect', { x: x - (side < 0 ? 0 : 60), y: -3, width: 60, height: 6, rx: 3, fill: '#46525E' })
    LIGHTS.push({ grp, i })
  }
  // trees on the verge
  const TREES = []
  for (let i = -1; i < WH / (14 * PXM) + 2; i++) for (const side of [-1, 1]) {
    const x = side < 0 ? RX0 - 3.2 * PXM - 120 - (i % 3) * 60 : RX1 + 3.2 * PXM + 120 + ((i + 1) % 3) * 60
    const grp = g(scroll)
    sv(grp, 'circle', { cx: x + 14, cy: 14, r: 64 + (i % 2) * 14, fill: '#05080B', opacity: 0.7 })
    sv(grp, 'circle', { cx: x, cy: 0, r: 60 + (i % 2) * 14, fill: '#0F1A16' })
    sv(grp, 'circle', { cx: x - 14, cy: -14, r: 34, fill: '#13221C' })
    TREES.push({ grp, i, period: 14 * PXM })
  }
  // the person (top-down): shadow, legs, body, head; arms swing a little
  const personWrap = g(svg)
  const halo = sv(personWrap, 'circle', { cx: 0, cy: 0, r: 120, fill: 'url(#lit)' })
  const ring = sv(personWrap, 'circle', { cx: 0, cy: 0, r: 70, fill: 'none', stroke: '#FFD400', 'stroke-width': 6, opacity: 0 })
  const person = g(personWrap)
  sv(person, 'ellipse', { cx: 10, cy: 12, rx: 30, ry: 22, fill: '#000', opacity: 0.45 })
  const legL = sv(person, 'rect', { x: -12, y: -6, width: 9, height: 26, rx: 4, fill: '#46525E' })
  const legR = sv(person, 'rect', { x: 3, y: -6, width: 9, height: 26, rx: 4, fill: '#46525E' })
  sv(person, 'ellipse', { cx: 0, cy: 0, rx: 23, ry: 15, fill: '#FF9F1C' })
  sv(person, 'circle', { cx: 0, cy: -2, r: 10, fill: '#F3D7B5' })
  sv(person, 'path', { d: 'M-10 -6 A10 10 0 0 1 10 -6 L10 -2 L-10 -2 Z', fill: '#2B2017' })
  // the car (top-down), headlight beams, brake lights
  const car = g(svg)
  const beams = g(car, { opacity: 0.9 })
  sv(beams, 'path', { d: `M-26 -4 L-170 -560 L60 -560 L-12 -4 Z`, fill: 'url(#beam)' })
  sv(beams, 'path', { d: `M12 -4 L-60 -560 L170 -560 L26 -4 Z`, fill: 'url(#beam)' })
  sv(car, 'rect', { x: -36, y: -8, width: 72, height: 160, rx: 22, fill: '#000', opacity: 0.5, transform: 'translate(8 10)' })
  sv(car, 'rect', { x: -36, y: 0, width: 72, height: 156, rx: 22, fill: '#E9EDF0' })
  sv(car, 'rect', { x: -28, y: 30, width: 56, height: 34, rx: 9, fill: '#1E2730' })
  sv(car, 'rect', { x: -27, y: 112, width: 54, height: 24, rx: 8, fill: '#1E2730' })
  sv(car, 'rect', { x: -30, y: 66, width: 60, height: 44, rx: 6, fill: '#D5DBE0' })
  sv(car, 'rect', { x: -32, y: 2, width: 18, height: 7, rx: 3, fill: '#FFF6D0' })
  sv(car, 'rect', { x: 14, y: 2, width: 18, height: 7, rx: 3, fill: '#FFF6D0' })
  const brakeL = sv(car, 'rect', { x: -33, y: 148, width: 20, height: 7, rx: 3, fill: '#FF3B30', opacity: 0.25 })
  const brakeR = sv(car, 'rect', { x: 13, y: 148, width: 20, height: 7, rx: 3, fill: '#FF3B30', opacity: 0.25 })
  const brakeGlow = sv(car, 'ellipse', { cx: 0, cy: 168, rx: 90, ry: 40, fill: 'url(#redglow)', opacity: 0 })
  // the measured gap, drawn on the road
  const gapG = g(svg)
  const gapLine = sv(gapG, 'line', { stroke: '#FFD400', 'stroke-width': 6, 'stroke-linecap': 'round' })
  const tickA = sv(gapG, 'line', { stroke: '#FFD400', 'stroke-width': 6, 'stroke-linecap': 'round' })
  const tickB = sv(gapG, 'line', { stroke: '#FFD400', 'stroke-width': 6, 'stroke-linecap': 'round' })
  const anchorGap = $('aGap'), anchorCar = $('aCar'), anchorPerson = $('aPer')
  // screen-space labels
  const lblGap = $('lGap'), lblSpeed = $('lSpeed'), lblTime = $('lTime'), lblClock = $('lClock'), lblMath = $('lMath'), lblBrake = $('lBrake'), bub = $('bub'), tagI = $('tagI'), dim = $('dim')
  const world = $('worldWrap')
  const placeAt = (anchor, el, dx = 0, dy = 0) => { const r = anchor.getBoundingClientRect(); el.style.left = (r.left + dx).toFixed(1) + 'px'; el.style.top = (r.top + dy).toFixed(1) + 'px' }
  const setAnchor = (a, x, y) => { a.style.left = x + 'px'; a.style.top = y + 'px' }
  const show = (e, k, dy = 14) => { e.style.opacity = clamp(k * 1.5).toFixed(3); e.style.transform = `translate(-50%, -50%) translateY(${((1 - eo(k)) * dy).toFixed(1)}px)`; e.style.display = k > 0.002 ? '' : 'none' }

  function render(t) {
    const dd = d(t) * PXM
    // the road moves under a fixed car
    dashes.forEach((r) => { const i = +r.getAttribute('data-i'); r.setAttribute('y', (((i * PERIOD + dd) % (PERIOD * Math.ceil(WH / PERIOD + 3))) - PERIOD).toFixed(1)) })
    const spanL = LP * Math.ceil(WH / LP + 3)
    LIGHTS.forEach(({ grp, i }) => grp.setAttribute('transform', `translate(0 ${((((i * LP + dd) % spanL) + spanL) % spanL - LP).toFixed(1)})`))
    TREES.forEach(({ grp, i, period }) => { const span = period * Math.ceil(WH / period + 3); grp.setAttribute('transform', `translate(0 ${((((i * period + dd) % span) + span) % span - period).toFixed(1)})`) })
    car.setAttribute('transform', `translate(${LANE_X} ${CAR_Y}) scale(1.3)`)
    // the person: on the right pavement, steps off the kerb into the lane (slowly, in slowed time)
    let px, walk
    if (MODE === 'moment') {
      const k = eio(win(t, 2.2, 6.7))
      px = lerp(RX1 + 1.6 * PXM, RX1 - 1.2 * PXM, k); walk = (t - 2.2) * (t < 3.4 ? 6 : 1.2)
    } else {
      const k = clamp((t - 0.6) / 6.5)
      px = lerp(RX1 - 1.2 * PXM, RX1 - 1.2 * PXM - 1.4 * 6.5 * PXM, k); walk = t * 6
    }
    const py = CAR_Y - (P_Y - d(t)) * PXM
    const sw = Math.sin(walk * 2.2) * 7
    legL.setAttribute('transform', `translate(0 ${(-sw).toFixed(1)})`); legR.setAttribute('transform', `translate(0 ${sw.toFixed(1)})`)
    personWrap.setAttribute('transform', `translate(${px.toFixed(1)} ${py.toFixed(1)})`)
    person.setAttribute('transform', 'rotate(-90) scale(2.1)')
    const rk = MODE === 'moment' ? win(t, 2.5, 3.3) : 0
    ring.setAttribute('r', (70 + 90 * eo(rk)).toFixed(1)); ring.setAttribute('opacity', (rk > 0 && rk < 1 ? 0.9 * (1 - rk) : 0).toFixed(3))
    // the gap line: from the car's nose to the person
    const gk = MODE === 'moment' ? eo(win(t, 3.7, 4.4)) : 1 - eio(win(t, 0.1, 0.5))
    const gy0 = CAR_Y - 8, gy1 = py + 40, gx = LANE_X + 130
    gapLine.setAttribute('x1', gx); gapLine.setAttribute('x2', gx); gapLine.setAttribute('y1', gy0); gapLine.setAttribute('y2', lerp(gy0, gy1, gk).toFixed(1))
    tickA.setAttribute('x1', gx - 22); tickA.setAttribute('x2', gx + 22); tickA.setAttribute('y1', gy0); tickA.setAttribute('y2', gy0)
    tickB.setAttribute('x1', gx - 22); tickB.setAttribute('x2', gx + 22); tickB.setAttribute('y1', gy1); tickB.setAttribute('y2', gy1)
    tickB.style.opacity = gk > 0.98 ? 1 : 0; gapG.style.opacity = gk > 0.001 ? 1 : 0
    setAnchor(anchorGap, gx + 40, (gy0 + gy1) / 2); setAnchor(anchorCar, LANE_X, CAR_Y + 101); setAnchor(anchorPerson, px, py)
    // brake lights in the close
    const braking = MODE === 'close' && t >= B0
    const bk = braking ? 1 : 0.25
    brakeL.setAttribute('opacity', bk); brakeR.setAttribute('opacity', bk); brakeGlow.setAttribute('opacity', braking ? 0.9 : 0)
    // camera: a slow push (moment) or a slow pull back (close); the world plane is tilted away from us
    const push = MODE === 'moment' ? eio(win(t, 0, 7.5)) : 1 - eio(win(t, 0, 5))
    world.style.transform = `translateY(${lerp(0, 40, push).toFixed(1)}px) scale(${lerp(1, 1.06, push).toFixed(4)})`
    // labels
    if (MODE === 'moment') {
      show(lblClock, win(t, M1, M1 + 0.5), 8); show(lblBrake, 0); bub.style.display = 'none'
      placeAt(anchorGap, lblGap, 50, 0); show(lblGap, win(t, 4.1, 4.6))
      placeAt(anchorCar, lblSpeed, -190, -60); show(lblSpeed, win(t, 5.0, 5.5))
      const fz = win(t, M2 - 0.1, M2 + 0.4)
      dim.style.opacity = (0.35 * fz).toFixed(3)
      placeAt(anchorGap, lblTime, 50, 120); show(lblTime, win(t, M2 + 0.25, M2 + 0.75), 20)
      placeAt(anchorGap, lblMath, 50, 215); show(lblMath, win(t, M2 + 0.9, M2 + 1.4), 8)
      lblSpeed.textContent = '61 km/h'
    } else {
      show(lblClock, 0); show(lblGap, 0); show(lblTime, 0); show(lblMath, 0)
      dim.style.opacity = (0.35 * (1 - win(t, 0, 0.4))).toFixed(3)
      placeAt(anchorCar, lblSpeed, -190, -60); show(lblSpeed, 1)
      lblSpeed.textContent = Math.round(closeSpeed(t) * 3.6) + ' km/h'
      placeAt(anchorCar, lblBrake, -190, -150); show(lblBrake, win(t, B0, B0 + 0.3) * (1 - win(t, B0 + TSTOP + 0.6, B0 + TSTOP + 1.0)))
      placeAt(anchorCar, bub, 120, -150); const kb = land(win(t, 2.8, 3.15)); bub.style.opacity = clamp(kb * 2); bub.style.transform = `translate(-50%, -50%) scale(${kb.toFixed(3)})`; bub.style.display = kb > 0.01 ? '' : 'none'
      const dots = bub.querySelectorAll('i'); dots.forEach((e, i) => { e.style.opacity = (0.35 + 0.65 * (0.5 + 0.5 * Math.sin(t * 7 - i * 0.9))).toFixed(2) })
    }
    tagI.style.opacity = (0.9 * win(t, 0.3, 0.8)).toFixed(3)
  }
  window.__render = render
  document.fonts.ready.then(() => render(0))
  render(0)
})()
