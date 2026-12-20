import assert from 'node:assert/strict';
import { connectVisualization, decodeVisualizationFrame } from '../src/Streamer/Frontend/src/webview/Visualization.ts';

// -----------------------------------------------------------------------------

// Populate the native shared-buffer layout so decoding and copy ownership are checked together.
const buffer = new ArrayBuffer(351584);
const data = new DataView(buffer);
data.setUint32(0, 8, true);
data.setUint32(4, 2, true);
data.setUint32(8, 31, true);
data.setBigUint64(16, 42n, true);
data.setBigUint64(24, 960n, true);
data.setFloat32(32, 0.5, true);
data.setFloat32(40, 120, true);
data.setFloat32(48, 0.25, true);
data.setFloat32(104, 0.125, true);
data.setFloat32(32876, 0.75, true);
data.setUint8(65648, 255);
data.setUint32(65720, 1, true);
data.setUint8(65724, 1);
data.setUint8(65788, 127);
data.setUint32(70396, 1, true);
data.setUint32(70400, 2, true);
data.setFloat32(70404, 4, true);
data.setBigUint64(70408, 480n, true);
data.setFloat32(70472, 0.375, true);
data.setUint32(332648, 1, true);
data.setUint8(332652, 1);
data.setUint8(332908, 128);
data.setFloat32(351340, 0.25, true);
data.setFloat32(351372, 0.75, true);
data.setUint32(351564, 1, true);
data.setBigUint64(351576, 123456789n, true);
const frame = decodeVisualizationFrame(buffer);
assert.equal(frame.sequence, 42n);
assert.equal(frame.endSampleIndex, 960n);
assert.equal(frame.bpm, 120);
assert.equal(frame.bpmValue, 120);
assert.equal(frame.bands[0], 0.25);
assert.equal(frame.fftRaw[0], 0.125);
assert.equal(frame.fftNormalized[0], 0.75);
assert.equal(frame.preview[0], 255);
assert.equal(frame.previewAvailable, true);
assert.equal(frame.previewAudioActive, true);
assert.equal(frame.previewTemporary, true);
assert.equal(frame.effectColors[0][0], 127);
assert.equal(frame.deviceColors[0][0], 128);
assert.equal(frame.diagnostics[0], 0.25);
assert.equal(frame.processorDetails[0][0], 0.75);
assert.equal(frame.trebleSample, 123456789n);
assert.equal(frame.spectralHistory[0].endSampleIndex, 480n);
assert.equal(frame.spectralHistory[0].magnitudes[0], 0.375);
data.setFloat32(104, 0, true);
assert.equal(frame.fftRaw[0], 0.125, 'decoded frame must not alias shared memory');
assert.throws(() => decodeVisualizationFrame(new ArrayBuffer(1)));
data.setUint32(4, 8194, true);
assert.throws(() => decodeVisualizationFrame(buffer));
data.setUint32(4, 2, true);

const listeners = new Map();
const messages = [];
const released = [];
let scheduled;
globalThis.window = {
    chrome: {
        webview: {
            addEventListener: (name, callback) => listeners.set(name, callback),
            removeEventListener: (name) => listeners.delete(name),
            postMessage: (message) => messages.push(message),
            releaseBuffer: (value) => released.push(value)
        }
    }
};
globalThis.requestAnimationFrame = (callback) => {
    scheduled = callback;
    return 1;
};
globalThis.cancelAnimationFrame = () => {
    scheduled = undefined;
};
const received = [];
const dispose = connectVisualization((value) => received.push(value), assert.fail);
assert.deepEqual(messages.pop(), {
    command: 'visualization-ready',
    version: 8
});
listeners.get('sharedbufferreceived')({
    additionalData: { kind: 'audio-visualization' },
    getBuffer: () => buffer
});
assert.deepEqual(messages.pop(), {
    command: 'visualization-next',
    acknowledge: false
});
listeners.get('message')({ data: { kind: 'audio-frame', available: true } });
assert.equal(received.length, 1);
assert.deepEqual(messages.pop(), { command: 'visualization-consumed' });
scheduled();
assert.deepEqual(messages.pop(), {
    command: 'visualization-next',
    acknowledge: true
});
listeners.get('message')({ data: { kind: 'audio-frame', available: false } });
assert.equal(received.length, 1);
dispose();
assert.deepEqual(released, [buffer]);
assert.equal(listeners.size, 0);
console.log('Visualization bridge tests passed');
