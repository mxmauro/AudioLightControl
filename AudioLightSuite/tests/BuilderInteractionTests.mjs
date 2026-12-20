import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { createRequire } from 'node:module';
import { fileURLToPath, pathToFileURL } from 'node:url';

const frontend = fileURLToPath(new URL('../src/Streamer/Frontend/', import.meta.url));
const require = createRequire(new URL('../src/Streamer/Frontend/package.json', import.meta.url));
const { createServer } = await import(pathToFileURL(require.resolve('vite')).href);
const server = await createServer({ root: frontend, server: { host: '127.0.0.1', port: 0, strictPort: false } });

try {
    await server.listen();
    const address = server.httpServer.address();
    const browser = process.env.CHROME_PATH ?? 'C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe';
    const url = `http://127.0.0.1:${address.port}/BuilderTest.html`;
    const output = await new Promise((resolve, reject) => {
        const child = spawn(browser, [
            '--headless',
            '--disable-gpu',
            '--no-sandbox',
            '--disable-extensions',
            '--dump-dom',
            '--virtual-time-budget=10000',
            url
        ]);
        let stdout = '';
        let stderr = '';
        child.stdout.on('data', (chunk) => (stdout += chunk));
        child.stderr.on('data', (chunk) => (stderr += chunk));
        child.on('error', reject);
        child.on('exit', (code) => (code === 0 ? resolve(stdout) : reject(new Error(stderr))));
    });
    assert.equal(output.match(/<pre id="result">([\s\S]*?)<\/pre>/)?.[1], 'PASS', 'Builder interaction test failed');
    console.log('Builder interaction tests passed');
} finally {
    await server.close();
}
