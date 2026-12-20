export const manualPalette = [
	'#ff0000',
	'#00ff00',
	'#0000ff',
	'#ffffff',
	'#ff5a00',
	'#7fff00',
	'#0080ff',
	'#ff66cc',
	'#ff00ff',
	'#ffff00',
	'#ffe4b5',
	'#ffc0cb',
	'#ff0080',
	'#ffaa00',
	'#ccff00',
	'#00d5ff',
	'#cc00ff',
	'#ffd500',
	'#00ffaa',
	'#0066ff',
	'#8000ff',
	'#800000',
	'#808000',
	'#008080',
	'#000080',
	'#800080',
	'#aa5500',
	'#00aa55',
	'#0040aa',
	'#aa00aa',
	'#552200',
	'#005522',
	'#001144',
	'#440044',
	'#ff8080',
	'#80ff80',
	'#80ffff',
	'#8080ff',
	'#ff80ff'
];

// -----------------------------------------------------------------------------

// Convert the manual controls to the 8-bit RGB values sent to devices.
export const hsvToRgb = (hue: number, saturation: number, brightness: number): number[] => {
	const chroma = (brightness / 100) * (saturation / 100);
	const segment = hue / 60;
	const intermediate = chroma * (1 - Math.abs((segment % 2) - 1));
	const offset = brightness / 100 - chroma;
	const rgb =
		segment < 1
			? [chroma, intermediate, 0]
			: segment < 2
				? [intermediate, chroma, 0]
				: segment < 3
					? [0, chroma, intermediate]
					: segment < 4
						? [0, intermediate, chroma]
						: segment < 5
							? [intermediate, 0, chroma]
							: [chroma, 0, intermediate];

	return rgb.map((channel) => Math.round((channel + offset) * 255));
};

export const rgbToHs = (hex: string): [number, number] => {
	const [red, green, blue] = [1, 3, 5].map((offset) => Number.parseInt(hex.slice(offset, offset + 2), 16) / 255);
	const max = Math.max(red, green, blue);
	const delta = max - Math.min(red, green, blue);
	let hue = 0;

	if (delta) {
		hue = max === red ? ((green - blue) / delta) % 6 : max === green ? (blue - red) / delta + 2 : (red - green) / delta + 4;
	}
	return [Math.round((hue * 60 + 360) % 360), max ? Math.round((delta / max) * 100) : 0];
};
