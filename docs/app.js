const $ = id => document.getElementById(id);
const explanations = {
  0: 'Trades what it can now. The rest waits in the book.',
  4: 'Takes the best available prices. Nothing waits in the book.',
  2: 'Trades what it can at your price or better, then drops the rest.',
  3: 'Trades the whole quantity at once, or nothing at all.'
};
let engine, timer, tape = [];

function start() {
  engine = {
    reset: Module.cwrap('ob_reset', null, []),
    place: Module.cwrap('ob_place', 'string', ['number', 'number', 'number', 'number']),
    cancel: Module.cwrap('ob_cancel', null, ['number']),
    state: Module.cwrap('ob_state', 'string', [])
  };
  seed();
}

function place(type, side, price, qty) {
  const r = JSON.parse(engine.place(type, side, price, qty));
  tape = r.trades.slice().reverse().concat(tape).slice(0, 12);
  return r;
}

function seed() {
  engine.reset();
  tape = [];
  [[99,40],[98,25],[97,60],[96,30],[95,45]].forEach(([p, q]) => place(0, 0, p, q));
  [[101,30],[102,55],[103,20],[104,45],[105,35]].forEach(([p, q]) => place(0, 1, p, q));
  $('result').textContent = '';
  render();
}

function rows(body, items, html, empty, cols) {
  body.innerHTML = items.length ? items.map(html).join('')
    : `<tr class="empty"><td colspan="${cols}">${empty}</td></tr>`;
}

function render() {
  const s = JSON.parse(engine.state());
  const asks = s.asks.slice(0, 8), bids = s.bids.slice(0, 8);
  const max = Math.max(1, ...asks.concat(bids).map(l => l[1]));
  const row = ([price, qty], isBid) => {
    const cell = `<td class="${isBid ? 'bid' : 'ask'}" style="--w:${qty / max * 100}%">${qty}</td>`;
    const mid = `<td class="price"><button type="button" data-price="${price}" aria-label="Use price ${price}">${price}</button></td>`;
    return `<tr>${isBid ? cell : '<td></td>'}${mid}${isBid ? '<td></td>' : cell}</tr>`;
  };
  const spread = asks.length && bids.length ? `Spread ${asks[0][0] - bids[0][0]}`
    : asks.length ? 'No buyers' : bids.length ? 'No sellers' : 'The book is empty. Send an order to start it.';
  $('ladder').innerHTML = asks.slice().reverse().map(l => row(l, false)).join('')
    + `<tr class="spread"><td colspan="3">${spread}</td></tr>`
    + bids.map(l => row(l, true)).join('');
  $('summary').textContent = `Best buy ${bids[0]?.[0] ?? 'none'}, best sell ${asks[0]?.[0] ?? 'none'}`;

  rows($('tape'), tape, t => `<tr><td>${t.price}</td><td>${t.qty}</td><td>#${t.buy}</td><td>#${t.sell}</td></tr>`,
    'No trades yet. Buy at the best sell price to make one.', 4);
  rows($('orders'), s.orders.slice().reverse().slice(0, 12), o =>
    `<tr><td>#${o.id}</td><td class="${o.side ? 's' : 'b'}">${o.side ? 'Sell' : 'Buy'}</td><td>${o.price}</td><td>${o.qty}</td>
     <td><button type="button" data-cancel="${o.id}">Cancel</button></td></tr>`,
    'No open orders.', 5);
}

$('ticket').addEventListener('submit', e => {
  e.preventDefault();
  if (!engine) return;
  const type = +$('type').value, side = +e.submitter.value, qty = +$('qty').value;
  const r = place(type, side, +$('price').value, qty);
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

$('ladder').addEventListener('click', e => {
  if (e.target.dataset.price) $('price').value = e.target.dataset.price;
});
$('orders').addEventListener('click', e => {
  if (e.target.dataset.cancel) { engine.cancel(+e.target.dataset.cancel); render(); }
});

function randomOrder() {
  const rand = (a, b) => a + Math.floor(Math.random() * (b - a + 1));
  const s = JSON.parse(engine.state());
  if (s.orders.length > 40) engine.cancel(s.orders[0].id);
  const bid = s.bids[0]?.[0], ask = s.asks[0]?.[0];
  const mid = bid && ask ? Math.round((bid + ask) / 2) : bid ?? ask ?? 100;
  const side = rand(0, 1);
  place(0, side, Math.max(1, mid + (side ? 1 : -1) * rand(-1, 4)), rand(1, 25));
  render();
}

function setFlow(on) {
  clearInterval(timer);
  if (on) timer = setInterval(randomOrder, 700);
  $('flow').setAttribute('aria-pressed', on);
  $('flow').textContent = on ? 'Stop random orders' : 'Start random orders';
}
$('flow').addEventListener('click', () => engine && setFlow($('flow').getAttribute('aria-pressed') !== 'true'));
$('reset').addEventListener('click', () => { if (engine) { setFlow(false); seed(); } });

// The engine may already be ready by the time this script runs.
if (Module.calledRun) start();
else Module.onRuntimeInitialized = start;
