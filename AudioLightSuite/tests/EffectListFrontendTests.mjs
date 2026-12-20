import assert from 'node:assert/strict';
import { connectEffectList } from '../src/Streamer/Frontend/src/webview/EffectList.ts';

let resolveList;
globalThis.window = {
    chrome: {
        webview: {
            addEventListener: () => {},
            removeEventListener: () => {},
            postMessage: () => {},
            hostObjects: {
                dashboard: {
                    getEffectList: () =>
                        new Promise((resolve) => {
                            resolveList = resolve;
                        })
                }
            }
        }
    }
};
const updates = [];
const dispose = connectEffectList((value) => updates.push(value));
resolveList('["scanner","beat-sparks"]');
await new Promise((resolve) => setTimeout(resolve, 0));
assert.deepEqual(updates, [['scanner', 'beat-sparks']]);
dispose();
// A late host response must not update a disposed subscriber.
const disposePending = connectEffectList((value) => updates.push(value));
disposePending();
resolveList('["ignored"]');
await new Promise((resolve) => setTimeout(resolve, 0));
assert.equal(updates.length, 1);
console.log('Effect list frontend tests passed');
