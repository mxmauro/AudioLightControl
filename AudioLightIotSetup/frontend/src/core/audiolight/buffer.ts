export type InputBuffer = DataView | ArrayBuffer | Uint8Array;

export const toDataView = (data: InputBuffer, label: string): DataView => {
	if (data instanceof DataView) {
		return data;
	}
	if (data instanceof Uint8Array) {
		return new DataView(data.buffer, data.byteOffset, data.byteLength);
	}
	if (Object.prototype.toString.call(data) === '[object ArrayBuffer]') {
		return new DataView(data);
	}
	throw new TypeError(`${label} is an unsupported input type`);
};
