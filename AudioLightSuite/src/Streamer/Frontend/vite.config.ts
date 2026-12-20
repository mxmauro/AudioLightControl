import { defineConfig } from 'vite';
import { svelte } from '@sveltejs/vite-plugin-svelte';
import tailwindcss from '@tailwindcss/vite';
import { viteSingleFile } from 'vite-plugin-singlefile';

// -----------------------------------------------------------------------------

// https://vite.dev/config/
export default defineConfig({
	plugins: [tailwindcss(), svelte(), viteSingleFile()],
	server: {
		host: '127.0.0.1',
		port: 5173,
		strictPort: true
	},
	build: {
		outDir: './dist'
	}
});
