// Runs the script of the web page in phone.h with a pretend phone, clock and board. node page.js [phone.h]
const fs = require('fs'), path = require('path'), vm = require('vm');
const page = fs.readFileSync(process.argv[2] || path.join(__dirname, '../../doom/phone.h'), 'utf8');
const code = page.split('<script>')[1].split('</script>')[0];
let now = 0, timers = [], sockets = [], checks = 0, fails = 0;
const check = (ok, what) => { checks++; if (!ok) { fails++; console.log('FAIL ' + what); } };
const at = (ms, f, every) => timers.push({t: now + ms, f, every});
const run = ms => {
  for (const end = now + ms; ;) {
    const next = timers.filter(x => x.t <= end).sort((a, b) => a.t - b.t)[0];
    if (!next) { now = end; return; }
    now = next.t;
    if (next.every) next.t += next.every; else timers.splice(timers.indexOf(next), 1);
    next.f();
  }
};
class WS {
  constructor() { this.readyState = 0; this.sent = []; sockets.push(this); at(20, () => { this.readyState = 1; this.onopen(); }); }
  send(s) { this.sent.push(s); if (s[0] != 't' && !this.deaf) at(20, () => { if (this.readyState == 1) this.onmessage({data: JSON.stringify(state)}); }); }
  close() { if (this.readyState > 1) return; this.readyState = 2; at(20, () => { this.readyState = 3; this.onclose(); }); }
}
const state = {game: 'doom', state: 'play', rom: '', err: ''};
const element = data => ({dataset: data, on: {}, style: {}, classList: {add() {}, remove() {}}, addEventListener(n, f) { this.on[n] = f; }, setPointerCapture() {}, getBoundingClientRect: () => ({left: 0, top: 0, width: 100, height: 100})});
const byKey = {}; for (const m of page.matchAll(/data-k=(\d+)/g)) byKey[m[1]] = element({k: m[1]});
const doom = {open: byKey[1], fire: byKey[2], left: byKey[4], right: byKey[8], gun: byKey[9]};
const ids = {}, document = Object.assign(element({}), {hidden: false, body: {}, getElementById: i => ids[i] = ids[i] || element({}), querySelectorAll: () => Object.values(byKey)});
vm.runInNewContext(code, {document, WebSocket: WS, location: {host: 'x'}, Date: {now: () => now}, setTimeout: (f, ms) => at(ms, f), setInterval: (f, ms) => at(ms, f, ms), JSON, Math});

const last = () => sockets[sockets.length - 1], msg = () => last().sent[last().sent.length - 1];
const press = (b, id) => b.on.pointerdown({pointerId: id, preventDefault() {}}), lift = (b, id) => b.on.pointerup({pointerId: id});
const hide = h => { document.hidden = h; document.on.visibilitychange(); };

run(3000); check(sockets.length == 1 && msg() == 'm0', 'connects and keeps in touch');
press(doom.gun, 1); check(msg() == 'm9', 'Gun sends ' + msg()); lift(doom.gun, 1);
press(doom.right, 1); press(doom.open, 2); check(msg() == 'm1', 'Step right and Open send ' + msg() + ', which must not be Gun');
lift(doom.open, 2); check(msg() == 'm8', 'then Step right again, not ' + msg());

hide(true); check(last().sent.slice(-2).join() == 'm0,p', 'lets go and pauses when hidden: ' + last().sent.slice(-2));
run(60000); check(sockets.length == 1, 'a hidden page connected ' + (sockets.length - 1) + ' more times');
hide(false); run(1000); check(sockets.length == 2 && last().sent[0] == '?', 'comes back when shown');
hide(true); run(5); hide(false); run(3000); check(sockets.length == 3 && last().readyState == 1, 'a quick look away: ' + sockets.length);
last().deaf = true; run(10000); check(sockets.length == 4 && last().readyState == 1, 'a silent board is called again: ' + sockets.length);
const says = s => { Object.assign(state, {score: 0, best: 0}, s); run(2000); return ids.m.textContent; };
check(says({game: 'sleigh', state: 'ready'}) == 'Press A to fly', 'Sleigh Run waits: ' + ids.m.textContent);
check(says({state: 'play', score: 3, best: 9}) == 'Score 3  Best 9' && document.body.className == 'pad', 'Sleigh Run score: ' + ids.m.textContent);
check(/data-g=sleigh>/.test(page), 'no Sleigh Run button');
console.log(`page: ${checks} checks, ${fails} failed`);
process.exit(fails ? 1 : 0);
