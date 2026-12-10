const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

function embeddedScript(file) {
    const header = fs.readFileSync(path.join(__dirname, '../src', file), 'utf8');
    return header.match(/R"JS\(([\s\S]*?)\)JS"/)[1];
}

const source = embeddedScript('controller_trackpad.h');
new vm.Script(source + embeddedScript('controller_web.h'));
const { Trackpad, scaleMotion, sensitivity } = new Function(
    source + '\nreturn { Trackpad, scaleMotion, sensitivity };'
)();

assert.deepEqual(scaleMotion(3, -4, 1.75), [5.25, -7]);
assert.deepEqual(scaleMotion(1, -2, 0), [0.5, -1]);
assert.deepEqual(scaleMotion(1, -2, 10), [3, -6]);
assert.equal(sensitivity(NaN), 1);

const events = [];
const pad = new Trackpad((...event) => events.push(event));
const expect = (...expected) => assert.deepEqual(events.splice(0), expected);

pad.down(1, 'touch', 0, 0, 0);
pad.move(1, 1, 0, 0.5);
pad.flush();
expect();
pad.move(1, 2, 0, 0.5);
pad.flush();
expect(['move_rel', 1, 0]);

pad.move(1, 12, 0, 1); // Pending mouse movement must not leak into scrolling.
pad.down(2, 'touch', 112, 200, 20);
pad.flush();
expect();
pad.move(1, 22, 8, 3);
pad.move(2, 122, 208, 3);
pad.flush();
expect(['scroll', -30, 24]);
assert.equal(pad.end(1, false, 40), false);
pad.flush();
expect();
pad.move(2, 125, 206, 2);
pad.flush();
expect(['move_rel', 6, -4]);
assert.equal(pad.end(2, false, 50), false);

pad.down(1, 'touch', 2, 2, 60);
pad.down(2, 'touch', 10, 10, 61);
assert.equal(pad.end(2, true, 62), false);
assert.equal(pad.end(1, false, 63), false);
expect();
pad.down(3, 'touch', 2, 2, 65);
assert.equal(pad.end(3, false, 120), true);
pad.down(4, 'touch', 2, 2, 125);
assert.equal(pad.end(4, false, 500), false);

pad.down(5, 'mouse', 2, 2, 501);
assert.equal(pad.down(6, 'touch', 4, 4, 502), false);
pad.move(5, 102, 2, 3);
pad.flush();
pad.flush();
expect(['move_rel', 120, 0], ['move_rel', 120, 0]);
pad.reset();
pad.flush();
expect();
