import { mount } from 'svelte';
import './App.css';
import App from './pages/Dashboard.svelte';

// -----------------------------------------------------------------------------

const app = mount(App, {
	// biome-ignore lint/style/noNonNullAssertion: Application MUST exist!
	target: document.getElementById('app')!
});

export default app;
