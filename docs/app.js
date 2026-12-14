// Prices are whole numbers inside the engine (paise), shown here in rupees.
// Wrapped so names here cannot overwrite the globals in engine.js.
(() => {
const $ = id => document.getElementById(id);
const TICK = 5, START = 245000, STEPS_PER_CANDLE = 12, MAX_CANDLES = 70;
const money = p => (p / 100).toLocaleString('en-IN', { minimumFractionDigits: 2, maximumFractionDigits: 2 });
const explanations = {
  0: 'Trades what it can now. The rest waits in the book.',
  4: 'Takes the best available prices. Nothing waits in the book.',
  2: 'Trades what it can at your price or better, then drops the rest.',
  3: 'Trades the whole quantity at once, or nothing at all.'
};
const rand = (a, b) => a + Math.floor(Math.random() * (b - a + 1));
let engine, timer, tape, candles, stats, fair, steps, mine, background;

function start() {
  engine = {
    reset: Module.cwrap('ob_reset', null, []),
    place: Module.cwrap('ob_place', 'string', ['number', 'number', 'number', 'number']),
    cancel: Module.cwrap('ob_cancel', null, ['number']),
    state: Module.cwrap('ob_state', 'string', [])
  };
  restart();
  run(!matchMedia('(prefers-reduced-motion: reduce)').matches);
}

// Every order goes through the engine; the charts only use the trades it returns.
function place(type, side, price, qty, yours) {
  const r = JSON.parse(engine.place(type, side, price, qty));
  if (yours) mine.add(r.id);
  else if (r.rests) background.push(r.id);
  for (const t of r.trades) {
    tape.unshift(t);
    stats.last = t.price;
    stats.open ??= t.price;
    stats.high = Math.max(stats.high ?? t.price, t.price);
    stats.low = Math.min(stats.low ?? t.price, t.price);
    stats.volume += t.qty;
    const c = candles[candles.length - 1];
    if (c.o === null) c.o = c.h = c.l = t.price;
    c.h = Math.max(c.h, t.price);
    c.l = Math.min(c.l, t.price);
    c.c = t.price;
    c.v += t.qty;
  }
  tape.length = Math.min(tape.length, 12);
  return r;
}

// One step of the simulated market.
function step() {
  if (steps++ % STEPS_PER_CANDLE === 0) {
    candles.push({ o: null, h: null, l: null, c: null, v: 0 });
    if (candles.length > MAX_CANDLES) candles.shift();
  }
  fair = Math.max(1000, fair + rand(-4, 4) * TICK);
  const side = rand(0, 1), away = side ? 1 : -1;
  const price = fair + away * rand(-3, 14) * TICK;
  if (Math.random() < 0.12) place(4, side, 0, rand(5, 40), false);
  else place(0, side, price, rand(1, 30), false);
  // Keep the book small. Your own orders are never cancelled here.
  while (background.length > 90) engine.cancel(background.shift());
}

function restart() {
  engine.reset();
  tape = []; candles = []; background = []; mine = new Set();
  stats = { last: null, open: null, high: null, low: null, volume: 0 };
  fair = START; steps = 0;
  for (let i = 0; i < STEPS_PER_CANDLE * MAX_CANDLES; i++) step();
  $('result').textContent = '';
  $('price').value = (stats.last / 100).toFixed(2);
  render();
}

function prepare(canvas) {
  const w = canvas.clientWidth, h = canvas.clientHeight, ratio = devicePixelRatio || 1;
  canvas.width = w * ratio;
  canvas.height = h * ratio;
  const g = canvas.getContext('2d');
  g.scale(ratio, ratio);
  g.font = '11px system-ui, sans-serif';
  g.textBaseline = 'middle';
  return [g, w, h];
}

const colour = name => getComputedStyle(document.documentElement).getPropertyValue(name).trim();

function drawCandles() {
  const [g, w, h] = prepare($('candles'));
  const data = candles.filter(c => c.o !== null);
  if (!data.length) return;
  const axis = 62, plot = w - axis, priceH = h * 0.78;
  const hi = Math.max(...data.map(c => c.h)), lo = Math.min(...data.map(c => c.l));
  const pad = Math.max(TICK * 4, (hi - lo) * 0.08);
  const y = p => (hi + pad - p) / (hi - lo + 2 * pad) * priceH;
  const slot = plot / MAX_CANDLES, maxVol = Math.max(...data.map(c => c.v));

  g.strokeStyle = colour('--line');
  g.fillStyle = colour('--mute');
  for (let i = 0; i <= 5; i++) {
    const p = lo - pad + (hi - lo + 2 * pad) * i / 5, at = Math.min(priceH - 6, Math.max(6, y(p)));
    g.beginPath(); g.moveTo(0, y(p)); g.lineTo(plot, y(p)); g.stroke();
    g.fillText(money(Math.round(p / TICK) * TICK), plot + 6, at);
  }

  data.forEach((c, i) => {
    const x = plot - (data.length - i) * slot + slot / 2;
    g.fillStyle = g.strokeStyle = colour(c.c >= c.o ? '--up' : '--down');
    g.beginPath(); g.moveTo(x, y(c.h)); g.lineTo(x, y(c.l)); g.stroke();
    g.fillRect(x - slot * 0.35, y(Math.max(c.o, c.c)), slot * 0.7, Math.max(1, Math.abs(y(c.o) - y(c.c))));
    g.globalAlpha = 0.4;
    g.fillRect(x - slot * 0.35, h - c.v / maxVol * (h - priceH - 6), slot * 0.7, c.v / maxVol * (h - priceH - 6));
    g.globalAlpha = 1;
  });

  const c = data[data.length - 1], tone = colour(c.c >= c.o ? '--up' : '--down');
  g.strokeStyle = tone; g.setLineDash([3, 3]);
  g.beginPath(); g.moveTo(0, y(c.c)); g.lineTo(plot, y(c.c)); g.stroke();
  g.setLineDash([]);
  g.fillStyle = tone; g.fillRect(plot + 2, y(c.c) - 9, axis - 2, 18);
  g.fillStyle = '#fff'; g.fillText(money(c.c), plot + 6, y(c.c));
  $('ohlc').textContent = `Open ${money(c.o)}   High ${money(c.h)}   Low ${money(c.l)}   Close ${money(c.c)}`;
}

function drawDepth(bids, asks) {
  const [g, w, h] = prepare($('depth'));
  if (!bids.length || !asks.length) return;
  // Only prices near the market, so one far-off order cannot flatten the chart.
  const mid = (bids[0][0] + asks[0][0]) / 2, near = ([p]) => Math.abs(p - mid) <= 600;
  bids = bids.filter(near); asks = asks.filter(near);
  if (!bids.length || !asks.length) return;
  const total = levels => { let sum = 0; return levels.map(([p, q]) => [p, sum += q]); };
  const b = total(bids), a = total(asks);
  const lo = b[b.length - 1][0], hi = a[a.length - 1][0];
  const max = Math.max(b[b.length - 1][1], a[a.length - 1][1]), base = h - 16;
  const x = p => (p - lo) / (hi - lo || 1) * w, y = q => base - q / max * (base - 6);

  for (const [side, tone, tint] of [[b, '--up', '--up-tint'], [a, '--down', '--down-tint']]) {
    g.beginPath();
    g.moveTo(x(side[0][0]), base);
    let last = 0;
    for (const [p, q] of side) { g.lineTo(x(p), y(last)); g.lineTo(x(p), y(q)); last = q; }
    g.strokeStyle = colour(tone); g.stroke();
    g.lineTo(x(side[side.length - 1][0]), base);
    g.fillStyle = colour(tint); g.fill();
  }
  g.fillStyle = colour('--mute');
  g.fillText(money(lo), 0, h - 7);
  g.textAlign = 'right'; g.fillText(money(hi), w, h - 7);
  g.fillText(`${max} units`, w, 8);
}

function rows(body, items, html, empty, cols) {
  body.innerHTML = items.length ? items.map(html).join('')
    : `<tr class="empty"><td colspan="${cols}">${empty}</td></tr>`;
}

function render() {
  const s = JSON.parse(engine.state());
  const totals = levels => { let sum = 0; return levels.slice(0, 9).map(([p, q]) => [p, q, sum += q]); };
  const asks = totals(s.asks), bids = totals(s.bids);
  const max = Math.max(1, ...asks.concat(bids).map(l => l[2]));
  const row = side => ([p, q, sum]) =>
    `<tr class="${side}" style="--w:${sum / max * 100}%"><td><button type="button" data-price="${p}">${money(p)}</button></td><td>${q}</td><td>${sum}</td></tr>`;
  const spread = asks.length && bids.length ? `Spread ${money(asks[0][0] - bids[0][0])}` : 'One side of the book is empty';
  const focused = document.activeElement?.dataset?.price;
  $('ladder').innerHTML = asks.slice().reverse().map(row('ask')).join('')
    + `<tr class="spread"><td colspan="3">${spread}</td></tr>` + bids.map(row('bid')).join('');
  if (focused) $('ladder').querySelector(`[data-price="${focused}"]`)?.focus();

  const change = stats.last - stats.open, tone = change >= 0 ? 'up' : 'down';
  $('last').textContent = money(stats.last);
  $('last').className = $('change').className = tone;
  $('change').textContent = `${change >= 0 ? '+' : ''}${money(change)} (${(change / stats.open * 100).toFixed(2)}%)`;
  $('high').textContent = money(stats.high);
  $('low').textContent = money(stats.low);
  $('volume').textContent = stats.volume.toLocaleString('en-IN');

  rows($('tape'), tape, t =>
    `<tr><td>${money(t.price)}</td><td>${t.qty}</td><td>#${t.buy}${mine.has(t.buy) ? ' (you)' : ''}</td><td>#${t.sell}${mine.has(t.sell) ? ' (you)' : ''}</td></tr>`,
    'No trades yet.', 4);

  // Rebuild only on change, so a Cancel button does not vanish mid-click.
  const open = s.orders.filter(o => mine.has(o.id)).reverse();
  const key = JSON.stringify(open);
  if ($('orders').dataset.key !== key) {
    $('orders').dataset.key = key;
    rows($('orders'), open, o =>
      `<tr><td>#${o.id}</td><td class="${o.side ? 'down' : 'up'}">${o.side ? 'Sell' : 'Buy'}</td><td>${money(o.price)}</td><td>${o.qty}</td>
       <td><button type="button" data-cancel="${o.id}">Cancel</button></td></tr>`,
      'You have no open orders. Place a limit order away from the last price to see one here.', 5);
  }

  drawCandles();
  drawDepth(s.bids, s.asks);
}

function run(on) {
  clearInterval(timer);
  timer = on ? setInterval(() => { step(); render(); }, 450) : null;
  $('flow').textContent = on ? 'Pause market' : 'Resume market';
}

$('ticket').addEventListener('submit', e => {
  e.preventDefault();
  if (!engine) return;
  const type = +$('type').value, side = +e.submitter.value, qty = +$('qty').value;
  const r = place(type, side, Math.round(+$('price').value * 100), qty, true);
  let text = `Order #${r.id}: filled ${r.filled} of ${qty}.`;
  if (r.rests) text += ` ${qty - r.filled} waiting in the book.`;
  else if (r.filled < qty) text += type === 3 ? ' Not enough quantity to fill it all, so nothing traded.' : ' The rest was dropped.';
  $('result').textContent = text;
  render();
});

function typeChanged() {
  $('explain').textContent = explanations[$('type').value];
  $('price').disabled = $('type').value === '4';
}
$('type').addEventListener('change', typeChanged);
typeChanged();

// pointerdown, because the book is redrawn too often for a reliable click.
for (const event of ['pointerdown', 'click']) {
  $('ladder').addEventListener(event, e => {
    const price = e.target.dataset.price;
    if (price) $('price').value = (price / 100).toFixed(2);
  });
}
$('orders').addEventListener('click', e => {
  if (e.target.dataset.cancel) { engine.cancel(+e.target.dataset.cancel); render(); }
});
$('flow').addEventListener('click', () => engine && run(!timer));
$('reset').addEventListener('click', () => engine && restart());
addEventListener('resize', () => engine && render());

// The engine may already be ready by the time this script runs.
if (Module.calledRun) start();
else Module.onRuntimeInitialized = start;
})();
