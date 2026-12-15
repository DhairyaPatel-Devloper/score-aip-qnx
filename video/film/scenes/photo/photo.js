/* The street on a real photograph: the car's view at dusk, a person at the edge of its lane, and an
   illustrated perception overlay (the car's path, a detection box, the distance, the time left).
   MODE 'moment': the approach slows and freezes on 1.8 s. MODE 'close': the car brakes and stops short. */
(() => {
  const MODE = window.MODE || 'moment'
  const C = window.CUES || {}
  const clamp = (x, a = 0, b = 1) => Math.min(b, Math.max(a, x))
  const lerp = (a, b, k) => a + (b - a) * k
  const win = (t, a, b) => clamp((t - a) / (b - a))
  const eo = (x) => 1 - Math.pow(1 - clamp(x), 4)
  const eio = (x) => { x = clamp(x); return x < 0.5 ? 4 * x * x * x : 1 - Math.pow(-2 * x + 2, 3) / 2 }
  const land = (x) => { x = clamp(x); const c = 1.56; return 1 + (c + 1) * Math.pow(x - 1, 3) + c * Math.pow(x - 1, 2) }
  const $ = (id) => document.getElementById(id)
  const NS = 'http://www.w3.org/2000/svg'
  const sv = (p, tag, at) => { const e = document.createElementNS(NS, tag); for (const k in at) e.setAttribute(k, at[k]); p.appendChild(e); return e }
  const M1 = (C.moment1 || [0.5])[0], M2 = (C.moment2 || [6.75])[0]
  const C1 = (C.close1 || [0.3])[0]
  // layout points (in the 1920x1080 plate)
  const PED = { x0: 1262, y0: 230, x1: 1405, y1: 608 }        // the woman at the edge of the lane
  const VAN = { x0: 506, y0: 216, x1: 694, y1: 404 }
  const F = { x: 1290, y: 520 }                                 // the camera pushes in on this point
  // the car's path in its lane: from the bottom right to the person's feet
  const PB = [[1640, 1080], [2140, 1080]], PT = [[1218, 612], [1448, 612]]
  const pathPts = (k) => { const yT = lerp(1080, 612, k); const u = (1080 - yT) / (1080 - 612)
    const l = [lerp(PB[0][0], PT[0][0], u), yT], r = [lerp(PB[1][0], PT[1][0], u), yT]
    return [[PB[0][0], 1080], l, r, [PB[1][0], 1080]] }
  const ego = $('egoPath'), clipPoly = $('pathClipPoly'), chevG = $('chev')
  const CHEV = []
  for (let i = 0; i < 9; i++) CHEV.push(sv(chevG, 'path', { d: '', fill: 'none', stroke: '#F3F5F6', 'stroke-width': 5, 'stroke-linecap': 'round', 'stroke-linejoin': 'round', opacity: 0.0 }))
  const corners = (g, b, L) => { g.innerHTML = ''; const { x0, y0, x1, y1 } = b
    for (const [x, y, dx, dy] of [[x0, y0, 1, 1], [x1, y0, -1, 1], [x0, y1, 1, -1], [x1, y1, -1, -1]])
      sv(g, 'path', { d: `M${x} ${y + dy * L} L${x} ${y} L${x + dx * L} ${y}`, 'stroke-linecap': 'round' }) }
  const pedBox = $('pedBox'), vanBox = $('vanBox')
  corners(vanBox, VAN, 26)
  // speed of the road in this mode, and how far the car has come (time slows as she steps out)
  const rate = (t) => MODE === 'moment' ? (t < 2.0 ? 1 : t < 3.3 ? lerp(1, 0.06, eio(win(t, 2.0, 3.3))) : t < M2 ? 0.06 : 0.06 * (1 - win(t, M2, M2 + 0.25))) : 0
  const scr = (x, y, cam) => [F.x + (x - F.x) * cam.s + cam.dx, F.y + (y - F.y) * cam.s + cam.dy]
  const place = (el, x, y) => { el.style.left = x.toFixed(1) + 'px'; el.style.top = y.toFixed(1) + 'px' }
  const show = (el, k, dy = 12) => { el.style.opacity = clamp(k * 1.5).toFixed(3); el.style.display = k > 0.002 ? '' : 'none'; return k }
  const grain = $('grain')
  function render(t) {
    // camera
    let s
    if (MODE === 'moment') s = lerp(1.0, 1.2, eio(win(t, 0.0, M2 - 0.1))) + 0.012 * eo(win(t, M2, M2 + 0.35))
    else { const B0 = C1 + 0.25, TS = 2.42; s = 1.212 + 0.1 * (1 - Math.pow(1 - clamp((t - B0) / TS), 2)) }
    const cam = { s, dx: 0, dy: 0 }
    $('cam').style.transform = `translate(${(F.x - F.x * s).toFixed(2)}px, ${(F.y - F.y * s).toFixed(2)}px) scale(${s.toFixed(4)})`
    // the frozen moment: colour drains, a cool tint
    const fz = MODE === 'moment' ? eo(win(t, M2 - 0.05, M2 + 0.4)) : 1 - eo(win(t, 0, 0.5))
    $('plate').style.filter = `saturate(${lerp(1.0, 0.25, fz).toFixed(3)}) brightness(${lerp(0.94, 0.72, fz).toFixed(3)}) contrast(1.06)`
    $('tint').style.opacity = (0.35 * fz).toFixed(3)
    // the path and its chevrons (they move at the car's speed)
    const kp = MODE === 'moment' ? eo(win(t, 1.4, 2.4)) : 1
    const pts = pathPts(kp)
    const ps = pts.map((p) => p.join(',')).join(' ')
    ego.setAttribute('points', ps); clipPoly.setAttribute('points', ps)
    const red = MODE === 'moment' ? win(t, M2, M2 + 0.3) : 1 - win(t, 3.6, 4.2)
    ego.setAttribute('fill', red > 0.5 ? 'url(#pathR)' : 'url(#path)')
    ego.style.opacity = (MODE === 'close' ? 1 - 0.6 * win(t, 3.0, 3.6) : 1).toFixed(3)
    let travel = 0; const N = Math.max(1, Math.round(t * 60)); for (let i = 0; i < N; i++) travel += rate((i + 0.5) / 60) / 60
    CHEV.forEach((c, i) => {
      const u = ((i / CHEV.length + travel * 0.9) % 1)             // 0 at the bottom, 1 at her feet
      const y = lerp(1080, 640, u), w = lerp(150, 40, u), x = lerp(1890, 1333, u)
      c.setAttribute('d', `M${x - w} ${y + w * 0.35} L${x} ${y} L${x + w} ${y + w * 0.35}`)
      c.setAttribute('stroke-width', lerp(7, 2.5, u).toFixed(1))
      c.setAttribute('opacity', (kp * (MODE === 'close' ? 1 - win(t, 2.6, 3.2) : 1) * 0.55 * Math.sin(Math.PI * u)).toFixed(3))
    })
    // detection boxes
    const kb = MODE === 'moment' ? land(win(t, 2.15, 2.6)) : 1
    const cx = (PED.x0 + PED.x1) / 2, cy = (PED.y0 + PED.y1) / 2
    const bb = { x0: lerp(cx, PED.x0, kb), y0: lerp(cy, PED.y0, kb), x1: lerp(cx, PED.x1, kb), y1: lerp(cy, PED.y1, kb) }
    corners(pedBox, bb, 30)
    const safe = MODE === 'close' && t > C1 + 0.25 + 2.42
    pedBox.setAttribute('stroke', safe ? '#31D07C' : red > 0.5 ? '#FF5A4E' : '#FFD400')
    pedBox.style.opacity = MODE === 'moment' ? win(t, 2.15, 2.3) : 1
    vanBox.setAttribute('opacity', (0.75 * (MODE === 'moment' ? win(t, 1.7, 2.1) : 1)).toFixed(3))
    // her label: distance counts down as the car comes, then holds while time slows
    const ped = $('ped'), [lx, ly] = scr(PED.x0 - 4, PED.y0 - 16, cam)
    place(ped, lx, ly); show(ped, MODE === 'moment' ? win(t, 2.4, 2.8) : 1)
    let dist = MODE === 'moment' ? lerp(40, 31, eio(win(t, 2.4, 4.4))) : 31 - (V0dist(t))
    $('pedm').textContent = (MODE === 'close' && safe) ? 'stopped 10 m short' : Math.round(dist) + ' m'
    ped.style.boxShadow = `inset 0 0 0 2px ${safe ? '#31D07C' : red > 0.5 ? '#FF5A4E' : '#FFD400'}`
    ped.querySelector('small').style.color = safe ? '#31D07C' : red > 0.5 ? '#FF5A4E' : '#FFD400'
    // speed
    const v = MODE === 'moment' ? 61 : Math.max(0, 61 - 61 * clamp((t - (C1 + 0.25)) / 2.42))
    $('kmh').textContent = Math.round(v)
    show($('speed'), MODE === 'moment' ? win(t, 0.3, 0.8) : 1)
    show($('clock'), MODE === 'moment' ? win(t, M1, M1 + 0.5) : 1 - win(t, 0, 0.4))
    // the time left
    show($('ttc'), MODE === 'moment' ? win(t, M2 + 0.25, M2 + 0.7) : 0); $('ttc').style.transform = `translate(-50%, -50%) scale(${lerp(0.94, 1, eo(win(t, M2 + 0.25, M2 + 0.8))).toFixed(3)})`
    show($('math'), MODE === 'moment' ? win(t, M2 + 0.9, M2 + 1.3) : 0)
    // the close: brake, stop, the co-pilot still talking
    const B0 = C1 + 0.25
    show($('brake'), MODE === 'close' ? win(t, B0, B0 + 0.2) * (1 - win(t, B0 + 3.0, B0 + 3.4)) : 0)
    const bub = $('bubble'), kq = MODE === 'close' ? land(win(t, 3.05, 3.45)) : 0
    bub.style.display = kq > 0.01 ? 'flex' : 'none'; bub.style.opacity = clamp(kq * 2); bub.style.transform = `scale(${kq.toFixed(3)})`; bub.style.transformOrigin = '0 100%'
    bub.querySelectorAll('i').forEach((e, i) => { e.style.opacity = (0.3 + 0.7 * (0.5 + 0.5 * Math.sin(t * 7 - i * 0.9))).toFixed(2) })
    $('tag').style.opacity = (0.9 * win(t, 0.3, 0.8)).toFixed(3)
    grain.style.transform = `translate(${(Math.sin(t * 91.7) * 31).toFixed(0)}px, ${(Math.cos(t * 77.3) * 29).toFixed(0)}px)`
  }
  function V0dist(t) { const B0 = C1 + 0.25, u = clamp(t - B0, 0, 2.42); return 16.94 * u - 0.5 * 7 * u * u }
  window.__render = render
  document.fonts.ready.then(() => render(0))
  render(0)
})()
