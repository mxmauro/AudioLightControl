interface WebViewBridge {
	hostObjects?: {
		dashboard?: { getEffectList(): Promise<string> };
	};
}

// -----------------------------------------------------------------------------

export const connectEffectList = (onUpdate: (names: string[]) => void) => {
	const host = (window as Window & { chrome?: { webview?: WebViewBridge } }).chrome?.webview;
	let disposed = false;
	const update = (value: unknown) => {
		if (!disposed && Array.isArray(value) && value.length <= 64 && value.every((item: unknown) => typeof item === 'string')) {
			onUpdate(value);
		}
	};
	const load = async () => {
		try {
			if (!host?.hostObjects?.dashboard) {
				throw new Error('Host object unavailable');
			}
			update(JSON.parse(await host.hostObjects.dashboard.getEffectList()));
		} catch {
			// The dashboard can remain usable without effect previews.
		}
	};

	void load();
	return () => {
		disposed = true;
	};
};
