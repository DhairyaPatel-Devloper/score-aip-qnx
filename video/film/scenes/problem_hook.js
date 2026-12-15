/* Twinlane: the problem scene's clock and notes on top of website-kit-124.
   window.__render(vt) takes the film's scene time, maps it to the template's own time and seeks it,
   then draws a chalk note ("a new neighbour") and the co-pilot's chat bubbles on the real scene time. */
(() => {
  const MAP = [[0, 0], [5.95, 3.95], [5.951, 18.65], [6.73, 19.9], [7.43, 20.75], [8.13, 21.45], [8.93, 22.2], [11.03, 22.44], [11.48, 23.3], [11.93, 23.45]]
  const remap = (t) => {
    if (t <= MAP[0][0]) return MAP[0][1]
    for (let i = 1; i < MAP.length; i++) if (t <= MAP[i][0]) { const [a, A] = MAP[i - 1], [b, B] = MAP[i]; return A + (B - A) * (t - a) / (b - a) }
    return MAP[MAP.length - 1][1]
  }
  const clamp = (x, a = 0, b = 1) => Math.min(b, Math.max(a, x))
  const win = (t, a, b) => clamp((t - a) / (b - a))
  const eback = (x) => { x = clamp(x); const c = 1.7; return 1 + (c + 1) * Math.pow(x - 1, 3) + c * Math.pow(x - 1, 2) }
  const eio = (x) => { x = clamp(x); return x < 0.5 ? 4 * x * x * x : 1 - Math.pow(-2 * x + 2, 3) / 2 }
  const NS = 'http://www.w3.org/2000/svg'
  const S4 = document.getElementById('s4')
  const lay = document.createElementNS(NS, 'svg')
  lay.setAttribute('width', 1920); lay.setAttribute('height', 1080); lay.setAttribute('viewBox', '0 0 1920 1080')
  lay.setAttribute('class', 'draw'); lay.style.cssText = 'position:absolute;left:0;top:0;overflow:visible;filter:url(#chalk)'
  S4.appendChild(lay)
  const arrow = document.createElementNS(NS, 'path')
  arrow.setAttribute('d', 'M900 884 C990 912 1070 880 1122 812 M1098 822 L1122 812 L1119 838')
  for (const [k, v] of Object.entries({ fill: 'none', stroke: 'var(--yellow)', 'stroke-width': 4, 'stroke-linecap': 'round', 'stroke-linejoin': 'round', pathLength: 1, 'stroke-dasharray': '1 1' })) arrow.setAttribute(k, v)
  lay.appendChild(arrow)
  const note = document.createElement('div')
  note.className = 'hand'
  note.style.cssText = 'left:556px;top:850px;font-size:46px;color:var(--yellow)'
  note.textContent = 'a new neighbour'
  S4.appendChild(note)
  // three chalk speech bubbles that pop out of the co-pilot while the voice says "a chatty language model"
  const BUB = [[1150, 702, 9.58], [1238, 648, 9.98], [1128, 598, 10.38]].map(([x, y, t0]) => {
    const g = document.createElementNS(NS, 'g')
    const b = document.createElementNS(NS, 'path')
    b.setAttribute('d', 'M-46 -26 Q-46 -40 -32 -40 H32 Q46 -40 46 -26 V2 Q46 16 32 16 H-6 L-22 32 L-18 16 H-32 Q-46 16 -46 2 Z')
    b.setAttribute('fill', 'var(--board)'); b.setAttribute('stroke', 'var(--chalk)'); b.setAttribute('stroke-width', 3.5); b.setAttribute('stroke-linejoin', 'round')
    g.appendChild(b)
    for (let i = -1; i <= 1; i++) { const c = document.createElementNS(NS, 'circle'); c.setAttribute('cx', i * 16); c.setAttribute('cy', -12); c.setAttribute('r', 4.5); c.setAttribute('fill', 'var(--chalk)'); g.appendChild(c) }
    lay.appendChild(g)
    return { g, x, y, t0 }
  })
  const write = (e, k) => { e.style.display = k > 0.001 ? '' : 'none'; e.style.clipPath = `inset(-40px ${((1 - clamp(k)) * 100).toFixed(2)}% -40px -40px)` }
  window.__render = (vt) => {
    const tt = remap(vt)
    window.dispatchEvent(new CustomEvent('hf-seek', { detail: { time: tt } }))
    const out = 1 - eio(win(vt, 10.98, 11.28))
    S4.style.transform = `scale(${(1 + 0.022 * eio(win(vt, 7.43, 11.13))).toFixed(4)})`
    write(note, win(vt, 8.38, 8.98)); note.style.opacity = out
    arrow.setAttribute('stroke-dashoffset', (1 - clamp(win(vt, 8.73, 9.13))).toFixed(3))
    arrow.style.display = vt > 8.73 ? '' : 'none'; arrow.style.opacity = out
    BUB.forEach((b) => {
      const k = eback(win(vt, b.t0, b.t0 + 0.32)) * (1 - eio(win(vt, b.t0 + 0.9, b.t0 + 1.15))) * out
      b.g.setAttribute('transform', `translate(${b.x} ${b.y}) scale(${k.toFixed(3)})`)
      b.g.style.display = k > 0.01 ? '' : 'none'
    })
  }
})()
