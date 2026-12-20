interface DashboardHost {
	request(request: string): Promise<string>;
}

// -----------------------------------------------------------------------------

export const callDashboard = async (command: Record<string, unknown>): Promise<unknown> => {
	const host = (window as Window & { chrome?: { webview?: { hostObjects?: { dashboard?: DashboardHost } } } }).chrome?.webview?.hostObjects
		?.dashboard;

	if (!host) {
		throw new Error('The dashboard host is unavailable.');
	}

	// Treat the native reply as untrusted before exposing its result to callers.
	const response: unknown = JSON.parse(await host.request(JSON.stringify(command)));

	if (!response || typeof response !== 'object' || !('ok' in response) || response.ok !== true) {
		throw new Error(
			response && typeof response === 'object' && 'error' in response && typeof response.error === 'string'
				? response.error
				: 'Unable to complete the requested operation.'
		);
	}
	return 'value' in response ? response.value : undefined;
};
